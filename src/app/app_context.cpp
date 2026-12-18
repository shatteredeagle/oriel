// SPDX-License-Identifier: MIT
#include "app_context.h"
#include "api/audio_sync.h"
#include "audio/platform/mediasession.h"
#include "audio/platform/mediasessionbridge.h"
#include "audio/qtaudiooutput.h"
#include <QDateTime>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QQmlContext>
#include <QTimer>

namespace abp {

AppContext::AppContext(const AppOptions &o, QObject *parent) : QObject(parent)
{
    m_settings = o.settings ? o.settings : new QSettings(this);
    m_client = new AbsClient(this);
    m_library = new LibraryModel(this);
    m_catalog = new LibraryCatalog(m_client, m_library, this);
    m_catalog->setPreferredLibraryId(m_settings->value(QStringLiteral("library/id")).toString());
    connect(m_catalog, &LibraryCatalog::currentChanged, this, [this] {
        if (!m_catalog->currentLibraryId().isEmpty())
            m_settings->setValue(QStringLiteral("library/id"), m_catalog->currentLibraryId());
    });
    m_session = new AppSession(m_catalog, this, m_client, o.tokenStore, o.sessionSettings);
    m_covers = new CoverCache(m_client, o.coversDir, this);

    if (o.downloadSource) {
        m_source = o.downloadSource;
    } else {
        m_itemSource = new AbsItemSource(new QNetworkAccessManager(this), this);
        m_source = m_itemSource;
    }
    const QString dlRoot = o.downloadsDir.isEmpty() ? DownloadManager::defaultRootDir() : o.downloadsDir;
    m_dlManager = new DownloadManager(m_source, dlRoot, this);
    m_pending = new EbookPendingStore(QDir(dlRoot).filePath(QStringLiteral("ebook-positions.json")), this);
    m_downloads = new DownloadsController(m_dlManager, m_client, m_covers, m_settings, this);
    m_backend = new OfflineBackend(m_client, m_dlManager, m_settings, this);
    m_backend->setAudioSync(new AudioPositionSync(m_client, QDir(dlRoot).filePath(QStringLiteral("audio-positions.json")), this));

    m_player = new PlayerController(m_backend, o.output ? o.output : new QtAudioOutput(this), o.player, this);
    m_player->setBookmarkClient(m_client);
    m_player->setSettings(m_settings);

    setupReader(o);
    connect(m_session, &Session::changed, this, &AppContext::onSessionChanged);
    connect(m_session, &Session::loggingOut, m_player, &PlayerController::stop);   // final sync needs the token
    if (o.mediaSession) setupMediaSession();
}

AppContext::~AppContext() { shutdown(); }

void AppContext::shutdown()
{
    if (!m_player) return;
    if (m_reader) m_reader->closeReader();
    m_player->shutdown();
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

void AppContext::publish(QQmlContext *ctx)
{
    ctx->setContextProperty(QStringLiteral("session"), m_session);
    ctx->setContextProperty(QStringLiteral("library"), m_library);
    ctx->setContextProperty(QStringLiteral("player"), m_player);
    ctx->setContextProperty(QStringLiteral("downloads"), m_downloads);
    ctx->setContextProperty(QStringLiteral("reader"), m_reader);
}

void AppContext::onSessionChanged()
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

// The ebook reader follows the audiobook: it learns the loaded book, the position and the audio chapters from the
// player, and asks the player to seek when the user chooses "Play from here". It never touches ABS progress itself.
void AppContext::setupReader(const AppOptions &o)
{
    ReaderController::Options ro;
    ro.settings = m_settings;
    ro.tokenStore = o.tokenStore;
    m_reader = new ReaderController(ro, this);
    connect(m_player, &PlayerController::bookIdChanged, m_reader, [this] { m_reader->probe(m_player->bookId()); });
    connect(m_player, &PlayerController::chaptersChanged, m_reader, [this] {
        QVector<AudioChapter> chs;
        const auto *cm = qobject_cast<ChapterModel *>(m_player->chapters());
        if (cm)
            for (const Chapter &c : cm->chapters()) chs.push_back({c.title, c.startSec});
        m_reader->setAudioChapters(chs);
    });
    connect(m_player, &PlayerController::positionChanged, m_reader, [this] { m_reader->onAudioPosition(m_player->positionSec()); });
    connect(m_reader, &ReaderController::seekRequested, m_player, &PlayerController::seek);

    // Ebook items: Audiobookshelf holds the file and the reading position (EPUB CFI), so the reader just asks.
    // A downloaded copy is read from disk; the position then comes from the server when it answers, else from here.
    connect(m_reader, &ReaderController::ebookRequested, this, [this](const QString &id) {
        if (!m_dlManager->ebookPath(id).isEmpty()) {
            m_localOpens.insert(id);
            m_client->fetchEbookPosition(id);
        } else {
            m_client->fetchEbook(id);
        }
    });
    connect(m_client, &AbsClient::ebookPositionFetched, this, [this](const QString &id, bool serverAnswered) {
        if (m_localOpens.remove(id)) openLocalEbook(id, serverAnswered);
    });
    connect(m_client, &AbsClient::ebookReady, m_reader, [this](const QString &id, const QByteArray &epub) {
        const BookProgress bp = m_client->progressFor(id);
        m_reader->onEbookData(id, epub, EbookPendingStore::startLocation(m_pending->get(id), bp.ebookLocation, bp.lastUpdate, true, m_client->skewMs()));
    });
    connect(m_client, &AbsClient::requestFailed, m_reader, [this](const QString &op, const QString &err, bool) {
        if (op == QLatin1String("ebook")) m_reader->onEbookFailed(m_reader->currentEbookId(), err);
    });
    connect(m_reader, &ReaderController::progressChanged, m_client, [this](const QString &id, const QString &cfi, double fraction, bool finished) {
        // Kept on disk first: if the server cannot be reached the position still survives and is uploaded later.
        m_pending->put({id, cfi, fraction, finished ? 1 : -1, QDateTime::currentMSecsSinceEpoch(), true});
        m_client->saveEbookProgress(id, cfi, fraction, finished ? 1 : -1);
        // ebook-only entries show reading progress as their progress; entries with audio keep it next to the audio's
        if (m_library->isEbookOnly(id)) m_library->updateProgress(id, fraction, finished);
        else m_library->updateEbookProgress(id, fraction);
    });
    connect(m_client, &AbsClient::ebookProgressDelivered, m_pending, &EbookPendingStore::markSynced);
    connect(m_client, &AbsClient::ebookBaseline, m_pending, &EbookPendingStore::setBaseline);
    connect(m_client, &AbsClient::ebookPositionSuperseded, m_pending, [this](const QString &id) {
        const BookProgress bp = m_client->progressFor(id);
        EbookPosition p = m_pending->get(id);                       // the newer position from the other device is the truth now
        p.cfi = bp.ebookLocation; p.fraction = bp.ebookProgress; p.savedAt = bp.lastUpdate;
        m_pending->put(p);
        m_pending->markSynced(id, p.cfi);
    });
    m_pendingTimer.setInterval(60000);
    connect(&m_pendingTimer, &QTimer::timeout, this, &AppContext::syncPendingEbookPositions);
    m_pendingTimer.start();
}

void AppContext::openLocalEbook(const QString &id, bool serverAnswered)
{
    QFile f(m_dlManager->ebookPath(id));
    if (!f.open(QIODevice::ReadOnly)) { m_client->fetchEbook(id); return; }   // the file vanished: fall back to the server
    const QByteArray epub = f.readAll();
    const BookProgress bp = m_client->progressFor(id);
    m_reader->onEbookData(id, epub, EbookPendingStore::startLocation(m_pending->get(id), bp.ebookLocation, bp.lastUpdate, serverAnswered, m_client->skewMs()));
}

void AppContext::syncPendingEbookPositions()
{
    if (!m_session->loggedIn() || !m_client->hasToken()) return;
    for (const QString &id : m_pending->dirtyIds()) {
        m_client->syncEbookProgress(m_pending->get(id));
    }
}

void AppContext::setupMediaSession()
{
    IPlatformMediaSession *ms = createPlatformMediaSession(this);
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
