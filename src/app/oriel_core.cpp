// SPDX-License-Identifier: MIT
#include "oriel_core.h"
#include "api/audio_sync.h"
#include "audio/platform/mediasession.h"
#include "audio/platform/mediasessionbridge.h"
#include "audio/qtaudiooutput.h"
#include <QDateTime>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QLockFile>
#include <QSet>
#include <QStandardPaths>
#include <algorithm>
#include <QTimer>

namespace abp {

// Wraps the real backend for a core that is not the writer: sessions are not started and progress never leaves.
class OrielCore::WriterGuard : public IPlaybackBackend {
public:
    WriterGuard(IPlaybackBackend *real, QObject *parent) : IPlaybackBackend(parent), m_real(real)
    {
        connect(real, &IPlaybackBackend::sessionStarted, this, &IPlaybackBackend::sessionStarted);
        connect(real, &IPlaybackBackend::sessionFailed, this, &IPlaybackBackend::sessionFailed);
    }
    void startSession(const QString &bookId) override
    {
        emit sessionFailed(bookId, QStringLiteral("This process is not the progress writer; play through the playback service"));
    }
    void syncSession(const QString &, double, double) override { ++m_dropped; }
    void closeSession(const QString &, double, double) override { ++m_dropped; }
    int dropped() const { return m_dropped; }
private:
    IPlaybackBackend *m_real;
    int m_dropped = 0;
};

OrielCore::OrielCore(const CoreOptions &o, QObject *parent) : QObject(parent), m_opts(o)
{
    const QString dlRoot = o.downloadsDir.isEmpty() ? DownloadManager::defaultRootDir() : o.downloadsDir;
    m_dataDir = !o.dataDir.isEmpty() ? o.dataDir
              : !o.downloadsDir.isEmpty() ? o.downloadsDir
              : QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);

    if (o.writerMode == CoreOptions::WriterMode::Enforce) {
        QDir().mkpath(m_dataDir);
        m_lock = std::make_unique<QLockFile>(QDir(m_dataDir).filePath(QStringLiteral("writer.lock")));
        m_lock->setStaleLockTime(30000);
        m_writer = m_lock->tryLock(0);
        if (!m_writer) m_lock.reset();
    }

    m_settings = o.settings ? o.settings : new QSettings(this);
    m_client = new AbsClient(this);
    m_library = new LibraryModel(this);
    m_catalog = new LibraryCatalog(m_client, m_library, this);
    m_catalog->setPreferredLibraryId(m_settings->value(QStringLiteral("library/id")).toString());
    connect(m_catalog, &LibraryCatalog::currentChanged, this, [this] {
        if (!m_catalog->currentLibraryId().isEmpty())
            m_settings->setValue(QStringLiteral("library/id"), m_catalog->currentLibraryId());
    });
    if (o.persistCatalog) {
        m_catalog->setPersistWritable(m_writer);
        m_catalog->setPersistPath(catalogPath());
    }
    m_session = new AppSession(m_catalog, this, m_client, o.tokenStore, o.sessionSettings);
    m_covers = new CoverCache(m_client, o.coversDir, this);

    if (o.downloadSource) {
        m_source = o.downloadSource;
    } else {
        m_itemSource = new AbsItemSource(new QNetworkAccessManager(this), this);
        m_source = m_itemSource;
    }
    m_dlManager = new DownloadManager(m_source, dlRoot, this);
    if (o.minFreeBytes > 0) m_dlManager->setMinFreeBytes(o.minFreeBytes);
    m_pending = new EbookPendingStore(QDir(dlRoot).filePath(QStringLiteral("ebook-positions.json")), this);
    m_downloads = new DownloadsController(m_dlManager, m_client, m_covers, m_settings, this);
    m_downloads->setNetworkMonitor(o.networkMonitor ? o.networkMonitor : createNetworkMonitor(this));
    m_backend = new OfflineBackend(m_client, m_dlManager, m_settings, this);
    if (m_writer)   // a read-only core never queues or uploads positions
        m_backend->setAudioSync(new AudioPositionSync(m_client, QDir(dlRoot).filePath(QStringLiteral("audio-positions.json")), this));
    m_playBackend = m_writer ? static_cast<IPlaybackBackend *>(m_backend) : new WriterGuard(m_backend, this);

    m_player = new PlayerController(m_playBackend, o.output ? o.output : new QtAudioOutput(this), o.player, this);
    m_player->setBookmarkClient(m_client);
    m_player->setSettings(m_settings);

    wireLibrary();
    connect(m_session, &Session::changed, this, &OrielCore::onSessionChanged);
    connect(m_session, &Session::loggingOut, m_player, &PlayerController::stop);   // final sync needs the token

    if (m_writer) {
        m_pendingTimer.setInterval(60000);
        connect(&m_pendingTimer, &QTimer::timeout, this, &OrielCore::syncPendingEbookPositions);
        m_pendingTimer.start();
    }
    if (o.browseSnapshot && m_writer) {
        m_snapshotTimer.setSingleShot(true);
        m_snapshotTimer.setInterval(2000);
        connect(&m_snapshotTimer, &QTimer::timeout, this, [this] {
            const Snapshot s = buildBrowseSnapshot();
            const QByteArray key = snapshotStructureKey(s);
            // Progress ticks every few seconds while playing: rewrite for those at most once a minute.
            if (key == m_lastSnapshotKey && QDateTime::currentMSecsSinceEpoch() - m_lastSnapshotWrite < 60000) return;
            writeBrowseSnapshot();
        });
        connect(m_catalog, &LibraryCatalog::itemsLoaded, this, &OrielCore::scheduleSnapshot);
        connect(m_catalog, &LibraryCatalog::restoredFromDisk, this, &OrielCore::scheduleSnapshot);
        connect(m_library, &QAbstractItemModel::dataChanged, this, &OrielCore::scheduleSnapshot);
        connect(m_downloads, &DownloadsController::revisionChanged, this, &OrielCore::scheduleSnapshot);
    }
    if (o.mediaSession && m_writer) setupMediaSession();
}

OrielCore::~OrielCore() { shutdown(); }

QString OrielCore::catalogPath() const { return QDir(m_dataDir).filePath(QStringLiteral("catalog.json")); }
QString OrielCore::snapshotPath() const { return QDir(m_dataDir).filePath(QStringLiteral("browse.json")); }

bool OrielCore::mayWrite(const char *what) const
{
    if (m_writer) return true;
    qWarning("OrielCore: refused to write %s: this core is not the single writer", what);
    return false;
}

void OrielCore::shutdown()
{
    if (!m_player) return;
    m_player->shutdown();
    if (m_writer) {
        m_catalog->saveNow();
        if (m_opts.browseSnapshot) writeBrowseSnapshot();
    }
    // The final sync is an HTTP request: give it a moment to leave before the event loop ends.
    if (m_backend->pendingCloses() > 0) {
        QEventLoop loop;
        QTimer::singleShot(3000, &loop, &QEventLoop::quit);
        QTimer poll;
        connect(&poll, &QTimer::timeout, &loop, [&] { if (m_backend->pendingCloses() == 0) loop.quit(); });
        poll.start(20);
        loop.exec();
    }
}

void OrielCore::onSessionChanged()
{
    const bool in = m_session->loggedIn();
    if (in) {
        if (m_itemSource) {                      // downloads authenticate like the client does
            m_itemSource->setServerUrl(m_client->serverUrl());
            m_itemSource->setToken(m_client->token());
        }
        if (!m_wasLoggedIn) { m_catalog->refresh(); syncPendingEbookPositions(); }
    } else if (m_wasLoggedIn) {
        m_player->stop();
        m_library->setBooks({});
        if (m_itemSource) m_itemSource->setToken({});
    }
    m_wasLoggedIn = in;
}

namespace {
QVariantMap detailToMap(const BookDetail &d)
{
    QVariantList chs;
    for (const Chapter &c : d.chapters)
        chs.push_back(QVariantMap{{QStringLiteral("title"), c.title}, {QStringLiteral("startSec"), c.startSec}, {QStringLiteral("endSec"), c.endSec}});
    return {{QStringLiteral("description"), d.description}, {QStringLiteral("chapters"), chs}};
}
}

// The `library` object's QML-visible extras (itemDetail, loading, error, refresh, lastUpdate), served from the catalog and the client.
// CoreServer mirrors the same calls for a UI process, so both paths expose one API.
void OrielCore::wireLibrary()
{
    connect(m_catalog, &LibraryCatalog::loadingChanged, m_library, [this] { m_library->setLoading(m_catalog->loading()); });
    connect(m_catalog, &LibraryCatalog::errorChanged, m_library, [this] { m_library->setError(m_catalog->error()); });
    m_library->setLoading(m_catalog->loading());
    m_library->setError(m_catalog->error());
    connect(m_library, &LibraryModel::refreshRequested, m_catalog, &LibraryCatalog::refresh);
    connect(m_library, &LibraryModel::itemDetailRequested, m_client, &AbsClient::fetchItemDetail);
    connect(m_client, &AbsClient::itemDetailReady, m_library, [this](const BookDetail &d) {
        if (!d.summary.bookId.isEmpty()) m_library->setItemDetail(d.summary.bookId, detailToMap(d));
    });
    connect(m_client, &AbsClient::requestFailed, m_library, [this](const QString &op, const QString &, bool) {
        if (op == QLatin1String("item")) m_library->failPendingDetails();
    });
    // Listening moves the entry up the Continue shelf: progress and lastUpdate follow the player (the server does the same).
    // Only at play, pause and the end, not while playing: a sort by progress or a filter would rebuild the list under the user's finger.
    connect(m_player, &PlayerController::playingChanged, this, [this] { noteListening(false); });
    connect(m_player, &PlayerController::bookFinished, this, [this] { noteListening(true); });
}

void OrielCore::noteListening(bool finished)
{
    const QString id = m_player->bookId();
    if (id.isEmpty()) return;
    const double dur = m_player->durationSec();
    const double p = dur > 0 ? std::clamp(m_player->positionSec() / dur, 0.0, 1.0) : 0.0;
    m_library->updateProgress(id, finished ? 1.0 : p, finished || p >= 0.999, QDateTime::currentMSecsSinceEpoch() + m_client->skewMs());
}

void OrielCore::syncPendingEbookPositions()
{
    if (!m_writer || !m_session->loggedIn() || !m_client->hasToken()) return;
    for (const QString &id : m_pending->dirtyIds()) {
        m_client->syncEbookProgress(m_pending->get(id));
    }
}

Snapshot OrielCore::buildBrowseSnapshot() const
{
    SnapshotInput in;
    in.books = m_library->allBooks();
    for (const BookSummary &b : in.books) {
        const qint64 t = m_client->progressFor(b.bookId).lastUpdate;
        if (t > 0) in.lastListened.insert(b.bookId, t);
    }
    for (const QString &id : m_dlManager->bookIds())
        if (m_dlManager->isDownloaded(id)) in.downloaded << id;
    in.generatedAt = QDateTime::currentMSecsSinceEpoch();
    return buildSnapshot(in);
}

bool OrielCore::writeBrowseSnapshot()
{
    if (!m_opts.browseSnapshot || !mayWrite("browse.json")) return false;
    // Never replace a snapshot that has a tree with an empty one (signed out, or before the first load).
    if (m_library->totalCount() == 0 && QFile::exists(snapshotPath())) return false;
    const Snapshot s = buildBrowseSnapshot();
    if (!writeSnapshotFile(snapshotPath(), snapshotToJson(s))) return false;
    m_lastSnapshotKey = snapshotStructureKey(s);
    m_lastSnapshotWrite = QDateTime::currentMSecsSinceEpoch();
    prefetchSnapshotCovers(s);
    emit snapshotWritten();
    return true;
}

void OrielCore::prefetchSnapshotCovers(const Snapshot &s)
{
    constexpr int kWidth = 512, kMaxRequests = 60;   // 512 px is what CoverProvider serves and the car shows
    int requests = 0;
    QSet<QString> seen;
    QStringList order = {QStringLiteral("tab:continue"), QStringLiteral("tab:recent"), QStringLiteral("tab:downloads")};
    for (auto it = s.nodes.constBegin(); it != s.nodes.constEnd(); ++it)
        if (!order.contains(it.key())) order << it.key();
    for (const QString &key : std::as_const(order)) {
        const auto node = s.nodes.constFind(key);
        if (node == s.nodes.constEnd()) continue;
        for (const SnapshotItem &item : node->items) {
            if (item.browsable || !item.id.startsWith(QLatin1String("book:"))) continue;
            const QString id = item.id.mid(5);
            if (seen.contains(id)) continue;
            seen.insert(id);
            if (m_covers->cachedUrl(id, kWidth).isValid()) continue;
            const QUrl own = m_dlManager->localCoverUrl(id);   // a downloaded book keeps its own cover: offline needs no network
            if (own.isLocalFile() && m_covers->adopt(id, kWidth, own.toLocalFile())) continue;
            if (requests >= kMaxRequests) return;
            ++requests;
            m_covers->request(id, kWidth);
        }
    }
}

void OrielCore::scheduleSnapshot()
{
    if (!m_snapshotTimer.isActive()) m_snapshotTimer.start();
}

void OrielCore::setupMediaSession()
{
    IPlatformMediaSession *ms = m_opts.mediaSessionImpl ? m_opts.mediaSessionImpl : createPlatformMediaSession(this);
    if (ms && ms->parent() != this) ms->setParent(this);
    if (!ms || !ms->start()) return;
    m_bridge = new MediaSessionBridge(m_player, ms, this);
    // The server's cover url carries the token and must not reach other apps: publish a local file.
    auto resolve = [this](const QUrl &) -> QUrl {
        const QString id = m_player->bookId();
        if (id.isEmpty()) return {};
        const QUrl own = m_dlManager->localCoverUrl(id);
        if (own.isValid()) return own;
        const QUrl cached = m_covers->cachedUrl(id, 512);
        if (!cached.isEmpty()) return cached;
        m_covers->request(id, 512);
        return {};
    };
    m_bridge->setArtUrlResolver(resolve);
    connect(m_covers, &CoverCache::coverReady, this, [this, resolve] { m_bridge->setArtUrlResolver(resolve); });
}

} // namespace abp
