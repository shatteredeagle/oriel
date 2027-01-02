// SPDX-License-Identifier: MIT
#include "oriel_core.h"
#ifdef Q_OS_UNIX
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif
#include "api/audio_sync.h"
#include "api/request_gate.h"
#include "api/stream_proxy.h"
#include "cast/cast_audio_output.h"
#include "cross_format_service.h"
#include "audio/platform/mediasession.h"
#ifdef Q_OS_ANDROID
#include "audio/platform/android/media3output.h"
#endif
#include "audio/platform/mediasessionbridge.h"
#ifndef ABP_NO_QT_MULTIMEDIA
#include "audio/qtaudiooutput.h"
#endif
#ifdef Q_OS_IOS
#include "audio/platform/ios/audiosession_ios.h"
#include "audio/platform/ios/avplayeroutput.h"
#endif
#include "reachability.h"
#include "sync_now.h"
#include <QDateTime>
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QEventLoop>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <algorithm>
#include <cmath>
#include <QTimer>
#include <QScopedValueRollback>

namespace abp {

namespace {
QString accountKeyOf(const QString &user, const QString &url)
{
    QString u = url.trimmed().toLower();
    while (u.endsWith(QLatin1Char('/'))) u.chop(1);
    if (user.trimmed().isEmpty() || u.isEmpty()) return {};
    return user.trimmed().toLower() + QLatin1Char('@') + u;
}
QString tagOf(const QString &key)
{
    if (key.isEmpty()) return QStringLiteral("_unowned");
    return QString::fromLatin1(QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha1).toHex().left(16));
}
bool moveFile(const QString &from, const QString &to)
{
    QDir().mkpath(QFileInfo(to).path());
    // Never deletes something that was not moved away first (R3P-19): a failed stash must not let the restore wipe the old
    // account's data, and a failed move is reported to the caller.
    if (QFileInfo(from).isDir()) {   // the downloaded books: one rename, never a copy of gigabytes
        if (QFileInfo::exists(to)) {
            if (!QFileInfo(to).isDir() || !QDir(to).isEmpty(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden)) return false;
            if (!QDir().rmdir(to)) return false;   // an empty directory only
        }
        return QDir().rename(from, to);
    }
    const QString backup = to + QStringLiteral(".prev");
    const bool hadDest = QFileInfo::exists(to);
    if (hadDest) {
        QFile::remove(backup);
        if (!QFile::rename(to, backup)) return false;
    }
    bool ok = QFile::rename(from, to);
    if (!ok && QFile::copy(from, to)) {   // another volume
        ok = QFileInfo(to).size() == QFileInfo(from).size();
        if (ok) QFile::remove(from); else QFile::remove(to);
    }
    if (hadDest) {
        if (ok) QFile::remove(backup); else QFile::rename(backup, to);
    }
    return ok;
}
}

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

int OrielCore::writerLockStaleTimeMs() const
{
    return m_lock ? m_lock->staleLockTime() : -1;
}

OrielCore::OrielCore(const CoreOptions &o, QObject *parent) : QObject(parent), m_opts(o)
{
    const QString dlRoot = o.downloadsDir.isEmpty() ? DownloadManager::defaultRootDir() : o.downloadsDir;
    m_dataDir = !o.dataDir.isEmpty() ? o.dataDir
              : !o.downloadsDir.isEmpty() ? o.downloadsDir
              : QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);

    if (o.writerMode == CoreOptions::WriterMode::Enforce) {
        QDir().mkpath(m_dataDir);
        m_lock = std::make_unique<QLockFile>(QDir(m_dataDir).filePath(QStringLiteral("writer.lock")));
        // 0: a lock is never "stale" because it is old. A live owner that holds it for hours keeps it; a crashed owner is still
        // cleared by the PID check.
        m_lock->setStaleLockTime(0);
#ifdef Q_OS_UNIX
        // QLockFile's stale check compares the PID and the executable name; on Android every process of the app has the same one, so a
        // dead core's lock can look alive when its PID is reused. An flock held for the life of the process is authoritative: the kernel
        // drops it when the holder dies (R3P-21).
        const QString flockPath = QDir(m_dataDir).filePath(QStringLiteral("writer.flock"));
        m_flockFd = ::open(QFile::encodeName(flockPath).constData(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
        const bool flockHeld = m_flockFd >= 0 && ::flock(m_flockFd, LOCK_EX | LOCK_NB) == 0;
        if (m_flockFd >= 0 && !flockHeld) { ::close(m_flockFd); m_flockFd = -1; }
        m_writer = false;
        if (flockHeld) {
            m_writer = m_lock->tryLock(0);
            if (!m_writer) {   // nobody holds the flock: whatever the lock file says is left by a dead process
                QFile::remove(m_lock->fileName());
                m_writer = m_lock->tryLock(0);
            }
        }
#else
        m_writer = m_lock->tryLock(0);
#endif
        if (!m_writer) m_lock.reset();
#ifdef Q_OS_UNIX
        if (!m_writer && m_flockFd >= 0) { ::close(m_flockFd); m_flockFd = -1; }
#endif
    }

    m_dlRoot = dlRoot;
    m_settings = o.settings ? o.settings : new QSettings(this);
    if (m_writer) {
        // Files left by an earlier run belong to the account that was signed in then (the one the session restores now).
        QSettings fallback(QStringLiteral("oriel"), QStringLiteral("oriel"));
        QSettings *ss = o.sessionSettings ? o.sessionSettings : &fallback;
        reconcileOwnerAtStart(accountKeyOf(ss->value(QStringLiteral("server/username")).toString(), ss->value(QStringLiteral("server/url")).toString()));
    }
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
        m_itemSource = new AbsItemSource(makeNam(this), this);
        m_source = m_itemSource;
        // The access token rotates while the core runs (hours, days): downloads must send the new one.
        connect(m_client, &AbsClient::tokenRefreshed, m_itemSource, [this](const QString &access, const QString &) {
            qInfo("auth: download source updated with the refreshed token");
            m_itemSource->setToken(access);
        });
    }
    m_dlManager = new DownloadManager(m_source, dlRoot, this);
    m_dlManager->setAuthRetry([this](std::function<void(bool)> done) { m_client->refreshAccessToken(std::move(done)); });   // R3P-2
    if (o.minFreeBytes > 0) m_dlManager->setMinFreeBytes(o.minFreeBytes);
    m_pending = new EbookPendingStore(QDir(dlRoot).filePath(QStringLiteral("ebook-positions.json")), this);
    connect(m_client, &AbsClient::ebookProgressRefused, m_pending, [this](const QString &id, const QString &cfi) {
        // The server will never take this position (item gone): drop it rather than retry it for the life of the process.
        if (m_pending->get(id).cfi != cfi) return;
        qWarning("sync: ebook book=%s refused by the server for good, dropped", qPrintable(id));
        m_pending->drop(id);
    });
    m_marks = new FinishedMarks(QDir(dlRoot).filePath(QStringLiteral("finished-marks.json")), this);
    m_cross = new CrossFormatService(QDir(dlRoot).filePath(QStringLiteral("cross-format.json")), m_library, m_client, m_settings, this);
    m_downloads = new DownloadsController(m_dlManager, m_client, m_covers, m_settings, this);
    m_downloads->setNetworkMonitor(o.networkMonitor ? o.networkMonitor : createNetworkMonitor(this));
    m_backend = new OfflineBackend(m_client, m_dlManager, m_settings, this);
    if (m_writer) {   // a read-only core never queues or uploads positions
        m_audioSync = new AudioPositionSync(m_client, QDir(dlRoot).filePath(QStringLiteral("audio-positions.json")), this);
        m_backend->setAudioSync(m_audioSync);
    }
    m_playBackend = m_writer ? static_cast<IPlaybackBackend *>(m_backend) : new WriterGuard(m_backend, this);

#ifdef Q_OS_IOS
    // iOS plays through AVPlayer (docs/ios/PLAN.md 3): request headers go to AVURLAsset, no loopback relay.
    IAudioOutput *out = o.output ? o.output : new AvPlayerAudioOutput(this);
    if (auto *av = dynamic_cast<AvPlayerAudioOutput *>(out)) {
        av->setHeaderProvider([](const QUrl &u) { return RequestGate::instance().headersFor(u); });
        // ATS: AVPlayer refuses cleartext http (iOS 27 ignores even the plist exceptions), so http streams, and any stream that needs the
        // Cloudflare token, go through the loopback relay (127.0.0.1 is covered by NSAllowsLocalNetworking).
        m_streamProxy = new StreamProxy(this, makeNam(this));
        m_streamProxy->setTokenProvider([this] { return m_client->token(); });
        av->setUrlRewriter([this](const QUrl &u) {
            if (u.scheme() != QLatin1String("http") && !StreamProxy::needed(u)) return u;
            if (!m_streamProxy->start()) return u;
            const QUrl w = m_streamProxy->wrap(u);
            return w.isEmpty() ? u : w;
        });
        // The gateway session rolls every ~30 minutes: the next range requests must carry the new one.
        connect(&RequestGate::instance(), &RequestGate::gatewayChanged, av, [av] { av->refreshHeaders(); });
    }
#else
    IAudioOutput *out = o.output ? o.output : new QtAudioOutput(this);
#endif
#ifndef ABP_NO_QT_MULTIMEDIA
    if (auto *qo = dynamic_cast<QtAudioOutput *>(out)) {
        // Qt Multimedia cannot send request headers: with a Cloudflare Access token the player reads through a loopback relay.
        m_streamProxy = new StreamProxy(this, makeNam(this));
        m_streamProxy->setTokenProvider([this] { return m_client->token(); });
        qo->setUrlRewriter([this](const QUrl &u) {
            if (!StreamProxy::needed(u) || !m_streamProxy->start()) return u;
            const QUrl w = m_streamProxy->wrap(u);
            return w.isEmpty() ? u : w;
        });
    }
#endif
#ifdef Q_OS_ANDROID
    if (auto *m3 = dynamic_cast<android::Media3AudioOutput *>(out))
    {
        // The stream URLs carry the access token they were made with; once it rotates, the Bearer header (which the server reads first) wins.
        m3->setHeaderProvider([this](const QUrl &u) {
            auto h = RequestGate::instance().headersFor(u);
            const QUrl base = m_client->serverUrl();
            if (m_client->hasToken() && u.host().compare(base.host(), Qt::CaseInsensitive) == 0 && u.port(-1) == base.port(-1))
                h.append({QByteArrayLiteral("Authorization"), "Bearer " + m_client->token().toUtf8()});
            return h;
        });
        // The gateway session rolls every ~30 minutes: the data source must get the new one (a seek or re-open uses it).
        connect(&RequestGate::instance(), &RequestGate::gatewayChanged, m3, [m3] { m3->refreshHeaders(); });
        // A refreshed access token must reach ExoPlayer too: its bearer is what the header provider computes (R3P-2).
        connect(m_client, &AbsClient::tokenRefreshed, m3, [m3] { m3->refreshHeaders(); });
    }
#endif
    cast::CastAudioOutput *castOut = nullptr;
    if (o.cast && m_writer) {
        // The player sees one output that is either this device's or the cast device's (docs/cast-design.md 5.5).
        castOut = new cast::CastAudioOutput(this);
        m_routing = new cast::RoutingAudioOutput(out, castOut, this);
        out = m_routing;
    }
    m_player = new PlayerController(m_playBackend, out, o.player, this);
    if (castOut) {
        PlayerController *pl = m_player;
        // The device gets the public url of the file and nothing else; the token url the player holds is only a key to find it.
        castOut->setMapper([pl](const QUrl &u, cast::CastTrackInfo *info) {
            if (!pl->publicTrackFor(u, &info->publicUrl, &info->mime)) return false;
            info->title = pl->title();
            info->author = pl->author();
            return true;
        });
        m_cast = new cast::CastController(m_routing, o.castDiscovery, this);
        m_cast->setPlayer(m_player);
        // The server forgot the session and opened a new one: its id is in the public urls, so the device loads again.
        connect(m_client, &AbsClient::sessionReopened, m_player, [this](const QString &playerId, const QString &newId) {
            if (m_player->sessionIdForCast() != playerId) return;
            m_player->refreshPublicUrls([this, newId](int index) { return m_client->publicTrackUrl(newId, index); });
            if (m_routing->casting()) m_player->rebindOutput();
        });
    }
    // Removing the download of the loaded book deletes the files the player was handed: let go of them first (R3P-18).
    connect(m_dlManager, &DownloadManager::aboutToRemove, m_player, [this](const QString &id) {
        if (m_player->bookId() == id) { qInfo("downloads: removing the loaded book, stopping playback first"); m_player->stop(); }
    });
    m_player->setBookmarkClient(m_client);
    // R3P-2: the stream urls carry the token of the time the book was loaded. Every file handed to the output gets the current one,
    // a 401 refreshes once and reloads the file, and a refresh while the book is paused reloads it with the new token.
    m_player->setUrlRefresher([this](const QUrl &u) { return m_client->withCurrentToken(u); });
    m_player->setAuthRetry([this](std::function<void(bool)> done) { m_client->refreshAccessToken(std::move(done)); });
    connect(m_client, &AbsClient::tokenRefreshed, m_player, &PlayerController::reloadSourceIfIdle);
    m_player->setSettings(m_settings);
#ifdef Q_OS_IOS
    {
        // The audio session (docs/ios/PLAN.md 3.3): a call or Siri takes the focus -> pause (no listened time accrues, the
        // position syncs); when the system says to resume, resume. Unplugged headphones follow "pause on unplug".
        auto &as = AudioSessionIos::instance();
        as.configure();
        auto resume = std::make_shared<bool>(false);
        connect(&as, &AudioSessionIos::interruptionBegan, m_player, [this, resume] {
            *resume = m_player->playing();
            if (*resume) m_player->pause();
        });
        connect(&as, &AudioSessionIos::interruptionEnded, m_player, [this, resume](bool shouldResume) {
            if (*resume && shouldResume) m_player->play();
            *resume = false;
        });
        connect(&as, &AudioSessionIos::routeLost, m_player, &PlayerController::audioBecomingNoisy);
        // The audio daemon restarted: every AVPlayer is dead. Rebuild them at the same position (the app keeps the state).
        if (auto *av = dynamic_cast<AvPlayerAudioOutput *>(out))
            connect(&as, &AudioSessionIos::mediaServicesReset, av, [this, av] {
                av->rebuildPlayers(m_player->bookId().isEmpty() ? -1 : qint64(m_player->positionSec() * 1000.0));
            });
        qInfo("audio session: %s", qPrintable(as.describe()));
#ifdef ABP_DEV_TOKEN
        // DEBUG BUILDS ONLY: ABP_DEV_FIRE_MEDIA_RESET_MS=<ms> fires the media-services-reset path (rebuildPlayers) every <ms> ms,
        // so the rebuild can be checked in the simulator, which cannot kill the audio daemon.
        if (const int ms = qEnvironmentVariableIntValue("ABP_DEV_FIRE_MEDIA_RESET_MS"); ms > 0) {
            auto *t = new QTimer(m_player);
            t->setInterval(ms);
            connect(t, &QTimer::timeout, &as, [&as] { qInfo("dev: firing mediaServicesReset"); emit as.mediaServicesReset(); });
            t->start();
        }
#endif
    }
#endif
#ifdef Q_OS_ANDROID
    // The Java player handles ACTION_AUDIO_BECOMING_NOISY itself; the setting only switches that on or off.
    if (auto *m3 = dynamic_cast<android::Media3AudioOutput *>(out)) {
        m3->setPauseOnUnplug(m_player->pauseOnUnplug());
        connect(m_player, &PlayerController::pauseOnUnplugChanged, m3, [this, m3] { m3->setPauseOnUnplug(m_player->pauseOnUnplug()); });
    }
#endif

    wireLibrary();
    m_visible = o.uiVisible;
    setExtraHeaders(m_settings->value(QStringLiteral("network/extraHeaders")).toString());
    connect(m_session, &Session::changed, this, &OrielCore::onSessionChanged);
    // A new service token, or the gateway letting us through again: whatever waited (queue, socket, pull) goes now.
    connect(&RequestGate::instance(), &RequestGate::accessChanged, this, [this] { if (!RequestGate::instance().blocked()) noteNetworkRegained(); });
    connect(&RequestGate::instance(), &RequestGate::blockedChanged, this, [this](bool b) {
        if (b) qInfo("remote access: the gateway refused the request, treating the server as offline");
        else noteNetworkRegained();
    });
    connect(m_session, &Session::sessionExpired, m_player, &PlayerController::pause);   // keep the position; the queue syncs after the next sign-in
    connect(m_session, &Session::loggingOut, m_player, &PlayerController::stop);   // final sync needs the token
    connect(m_player, &PlayerController::bookIdChanged, this, [this] { ++m_resumeGen; m_resumePending = false; });   // a late conversion answer is for another book
    // The server marker: a book that just loaded gets what the server was last heard to hold; our own sync / upload of the loaded
    // book means the server holds our position now.
    connect(m_player, &PlayerController::bookIdChanged, this, [this] {
        if (!m_player->hasBook()) return;
        const ServerMark m = m_serverMarks.value(m_player->bookId());
        m_player->setServerPosition(m_player->bookId(), m.sec, m.device);
    });
    connect(m_client, &AbsClient::sessionSynced, this, [this] { if (m_player->hasBook()) clearServerMark(m_player->bookId()); });

    if (m_writer) {
        // Cross-device sync (docs/sync.md): a socket for the live case, batched pulls for what it cannot cover.
        connect(m_client, &AbsClient::progressPulled, this, [this](const QHash<QString, BookProgress> &all) {
            m_pulling = false;
            onPulled(all, m_pullWhy);
            if (m_pullAgain) { m_pullAgain = false; catchUp("socket"); }
        });
        connect(m_client, &AbsClient::progressReady, this, [this](const QHash<QString, BookProgress> &all) { onPulled(all, "login"); });
        connect(m_client, &AbsClient::requestFailed, this, [this](const QString &op, const QString &, bool) {
            if (op != QLatin1String("pull")) return;
            m_pulling = false;
            if (m_pullAgain) { m_pullAgain = false; catchUp("socket"); }
        });
        // The queue's own fetch decided for the server (R3P-4): a loaded, paused book follows, like for a pull or a socket event.
        // applyRemoteProgress does that itself (with the device's name in the notice), so it is skipped while it runs.
        connect(m_audioSync, &AudioPositionSync::positionAdopted, this, [this](const QString &id, double sec) {
            if (m_inApplyRemote || !m_player->hasBook() || m_player->bookId() != id || m_player->playing()) return;
            if (m_player->followRemotePosition(sec)) { qInfo("sync: queue book=%s loaded and paused here, moved to %.1f", qPrintable(id), sec); clearServerMark(id); }
        });
        connect(m_audioSync, &AudioPositionSync::positionUploaded, this, [this](const QString &id, double) { clearServerMark(id); });
        connect(m_audioSync, &AudioPositionSync::conflictResolved, this, [this](const QString &, bool localWon, double usedSec, double otherSec, qint64, bool significant) {
            if (!significant) return;
            auto hms = [](double s) { const int t = int(s); return QStringLiteral("%1:%2:%3").arg(t / 3600).arg(t / 60 % 60, 2, 10, QLatin1Char('0')).arg(t % 60, 2, 10, QLatin1Char('0')); };
            m_player->postNotice(localWon ? tr("Kept this device's position (%1); another device was at %2").arg(hms(usedSec), hms(otherSec))
                                          : tr("Continuing from another device at %1 (this one was at %2)").arg(hms(usedSec), hms(otherSec)));
        });
        if (o.realtime) {
            m_realtime = new RealtimeClient(m_client, this);
            connect(m_realtime, &RealtimeClient::progressUpdated, this, [this](const QString &id, const BookProgress &bp, const QString &device) {
                if (m_client->ownsSession(bp.sessionId)) {   // the server's echo of our own sync (R3P-5): never another device
                    m_client->noteRemoteProgress(id, bp);
                    clearServerMark(id);
                    return;
                }
                applyRemoteProgress(id, bp, "socket", device);
            });
            connect(m_realtime, &RealtimeClient::progressListUpdated, this, [this](const QHash<QString, BookProgress> &all) { onPulled(all, "socket", true); });
            connect(m_realtime, &RealtimeClient::onlineChanged, this, [this](bool on) { if (on) catchUp("socket"); });   // whatever happened while it was down
            connect(m_player, &PlayerController::playingChanged, this, &OrielCore::evaluateRealtime);
            m_idleTimer.setSingleShot(true);
            connect(&m_idleTimer, &QTimer::timeout, this, [this] {
                if (busy() || !m_realtime->isRunning()) return;
                qInfo("realtime: idle for %d s in the background, disconnecting (battery)", m_opts.idleDisconnectMs / 1000);
                m_realtime->stop();
            });
        }
        if (o.watchNetwork) {
            m_reach = new ReachabilityWatcher(this);
            connect(m_reach, &ReachabilityWatcher::regained, this, &OrielCore::noteNetworkRegained);
        }
        m_pendingTimer.setInterval(60000);
        connect(&m_pendingTimer, &QTimer::timeout, this, &OrielCore::syncPendingEbookPositions);
        m_pendingTimer.start();
    }
    m_syncNow = new SyncNow(this);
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

OrielCore::~OrielCore()
{
    shutdown();
#ifdef Q_OS_UNIX
    if (m_flockFd >= 0) { ::close(m_flockFd); m_flockFd = -1; }
#endif
}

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
    if (m_cast) m_cast->shutdown();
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

QString OrielCore::annotationsDir() const
{
    // The reader keeps its highlights and notes in <AppData>/reader/annotations.json (AnnotationStore::defaultPath).
    if (m_opts.dataDir.isEmpty() && m_opts.downloadsDir.isEmpty())
        return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath(QStringLiteral("reader"));
    return QDir(m_dataDir).filePath(QStringLiteral("reader"));
}

QList<QPair<QString, QString>> OrielCore::accountFiles() const
{
    return {{m_dlRoot, QStringLiteral("audio-positions.json")}, {m_dlRoot, QStringLiteral("ebook-positions.json")},
            {m_dlRoot, QStringLiteral("finished-marks.json")}, {m_dlRoot, QStringLiteral("cross-format.json")},
            {m_dataDir, QStringLiteral("catalog.json")},       {m_dataDir, QStringLiteral("browse.json")},
            {m_dlRoot, QStringLiteral("index.json")},          {m_dlRoot, QStringLiteral("books")},   // the downloads and their index
            {m_dataDir, QStringLiteral("lastplayed.json")},    {annotationsDir(), QStringLiteral("annotations.json")}};
}

// The offline playback position of books without a position queue lives in the app settings (offline_backend.cpp); it is
// per account like the files, held under heldOfflinePositions/<tag>/.
void OrielCore::holdOfflinePositions(const QString &tag, bool hold)
{
    if (!m_settings) return;
    const QString live = QStringLiteral("offline/position"), held = QStringLiteral("heldOfflinePositions/") + tag;
    const QString from = hold ? live : held, to = hold ? held : live;
    m_settings->beginGroup(from);
    const QStringList keys = m_settings->allKeys();
    QVariantList vals;
    for (const QString &k : keys) vals << m_settings->value(k);
    m_settings->endGroup();
    for (int i = 0; i < keys.size(); ++i) {
        m_settings->setValue(to + QLatin1Char('/') + keys[i], vals[i]);
        m_settings->remove(from + QLatin1Char('/') + keys[i]);
    }
    if (!keys.isEmpty()) m_settings->sync();
}

// Moves the files in place to accounts/<tag>/. True when something moved.
bool OrielCore::stashActive(const QString &tag, const QString &label)
{
    bool any = false;
    for (const auto &f : accountFiles()) {
        const QString src = QDir(f.first).filePath(f.second);
        if (!QFileInfo::exists(src)) continue;
        if (moveFile(src, QDir(f.first).filePath(QStringLiteral("accounts/%1/%2").arg(tag, f.second)))) any = true;
        else { m_moveFailed = true; qWarning("accounts: could not hold %s", qPrintable(src)); }
    }
    holdOfflinePositions(tag, true);
    if (any && !label.isEmpty()) {   // a human name for the held queue (Settings: "n changes are waiting for ...")
        QFile lf(QDir(m_dlRoot).filePath(QStringLiteral("accounts/%1/label.txt").arg(tag)));
        if (lf.open(QIODevice::WriteOnly | QIODevice::Truncate)) lf.write(label.toUtf8());
    }
    return any;
}

bool OrielCore::restoreStash(const QString &tag)
{
    bool any = false;
    for (const auto &f : accountFiles()) {
        const QString src = QDir(f.first).filePath(QStringLiteral("accounts/%1/%2").arg(tag, f.second));
        if (!QFileInfo::exists(src)) continue;
        if (moveFile(src, QDir(f.first).filePath(f.second))) any = true;
        else { m_moveFailed = true; qWarning("accounts: could not bring back %s", qPrintable(src)); }
    }
    holdOfflinePositions(tag, false);
    return any;
}

// A change of owner is two phases (hold the old account's files, bring back the new one's). The marker names both accounts and the
// phase, and is written first; owner.txt is written last. A crash in between is finished at the next start (recoverTransition),
// so one account's files are never filed under another's tag.
void OrielCore::writeTransition(const QString &from, const QString &to, const char *phase)
{
    QSaveFile f(QDir(m_dlRoot).filePath(QStringLiteral("accounts/transition.json")));
    QDir().mkpath(QFileInfo(f.fileName()).path());
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(QJsonObject{{"from", from}, {"to", to}, {"phase", QString::fromLatin1(phase)}}).toJson(QJsonDocument::Compact));
    f.commit();
}

void OrielCore::writeOwner()
{
    QSaveFile f(QDir(m_dlRoot).filePath(QStringLiteral("accounts/owner.txt")));
    QDir().mkpath(QFileInfo(f.fileName()).path());
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(m_owner.toUtf8());
    f.commit();
}

void OrielCore::finishTransition()
{
    writeOwner();
    QFile::remove(QDir(m_dlRoot).filePath(QStringLiteral("accounts/transition.json")));
}

void OrielCore::recoverTransition()
{
    QFile f(QDir(m_dlRoot).filePath(QStringLiteral("accounts/transition.json")));
    if (!f.open(QIODevice::ReadOnly)) return;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    f.close();
    if (!o.contains(QLatin1String("to"))) { QFile::remove(f.fileName()); return; }
    const QString from = o.value("from").toString(), to = o.value("to").toString();
    qWarning("accounts: finishing an interrupted account change");
    if (o.value("phase").toString() == QLatin1String("stash")) stashActive(tagOf(from));   // the files in place are still the old account's
    if (!to.isEmpty()) restoreStash(tagOf(to));                                              // in phase "restore" the old ones are held already
    m_owner = to;
    finishTransition();
}

void OrielCore::reloadStores()
{
    if (m_audioSync) m_audioSync->store()->reload();
    if (m_pending) m_pending->reload();
    if (m_marks) m_marks->reload();
    if (m_cross) m_cross->store()->reload();
    m_finInflight.clear();
    m_finResend.clear();
}

// Before the stores are read: files without an owner belong to the account signed in at first load (migration from builds
// that kept no owner); files of another account, or any file when nobody is signed in, are put aside.
void OrielCore::reconcileOwnerAtStart(const QString &initialKey)
{
    recoverTransition();
    QFile f(QDir(m_dlRoot).filePath(QStringLiteral("accounts/owner.txt")));
    m_owner = f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()).trimmed() : QString();
    f.close();
    bool haveFiles = false;
    for (const auto &af : accountFiles()) haveFiles |= QFileInfo::exists(QDir(af.first).filePath(af.second));
    if (m_owner.isEmpty()) {
        if (!initialKey.isEmpty()) m_owner = initialKey;            // legacy files (or none): the signed-in account owns them
        else if (haveFiles) {                                        // nobody signed in: held, never restored
            writeTransition(m_owner, {}, "stash");
            stashActive(tagOf({}));
        }
    } else if (m_owner != initialKey) {
        writeTransition(m_owner, initialKey, "stash");
        stashActive(tagOf(m_owner), m_owner);                                 // a different account (or none) is signing in: hold these
        writeTransition(m_owner, initialKey, "restore");
        m_owner = initialKey;
        if (!initialKey.isEmpty()) restoreStash(tagOf(initialKey));   // its held queue comes back
    }
    finishTransition();
}

// `key` empty: signed out. Called on every session change, before anything can be uploaded.
void OrielCore::bindAccount(const QString &key)
{
    if (!m_writer || key == m_owner) return;
    qInfo("accounts: the stores change owner (%s -> %s)", m_owner.isEmpty() ? "none" : "account", key.isEmpty() ? "none" : "account");
    // Nothing of the old account may keep running: the player (its last position goes to the old queue), the transfers (they
    // carry the old token), then the caches.
    if (m_player && m_player->hasBook()) m_player->stop();
    if (m_backend) m_backend->forgetLive();   // a late answer of the old account's session must not reach the next account's stores
    if (m_itemSource) m_itemSource->setToken({});
    if (m_dlManager) m_dlManager->releaseAll();
    m_catalog->resetForAccountChange();    // stops the catalog's own save timer first
    const QString from = m_owner;
    writeTransition(from, key, "stash");
    m_moveFailed = false;
    stashActive(tagOf(from), from);             // held for that account; files that had no owner go to "_unowned"
    if (m_moveFailed) {
        // Part of the old account's files could not be put aside (on Windows a file that is still open). Nothing is deleted: what
        // moved goes back, the old account keeps its files and the new one is signed out again.
        qWarning("accounts: the account change failed, staying with the old files and signing out");
        m_moveFailed = false;
        restoreStash(tagOf(from));
        finishTransition();   // m_owner is still the old account
        m_moveFailed = false;
        if (m_player) m_player->postNotice(tr("Could not switch accounts: files of the previous account are in use. Signed out; try again."));
        if (!key.isEmpty() && m_session) QTimer::singleShot(0, m_session, [this] { m_session->logout(); });
        return;
    }
    writeTransition(from, key, "restore");
    reloadStores();                        // empty now: nothing of the old account can be sent
    m_covers->clear();
    m_owner = key;
    if (!key.isEmpty()) restoreStash(tagOf(key));
    reloadStores();
    if (m_dlManager) m_dlManager->reload();   // the new account's own downloads (none when it has none)
    m_lastSnapshotKey.clear();
    finishTransition();
    if (!key.isEmpty() && m_opts.persistCatalog) m_catalog->setPersistPath(catalogPath());   // the account's own cached library, if held
    emit accountChanged();
    if (m_audioSync && !key.isEmpty() && m_client->hasToken()) m_audioSync->syncAll();
}

void OrielCore::onSessionChanged()
{
    const bool in = m_session->loggedIn();
    if (m_writer) {
        const QString key = accountKeyOf(m_session->username(), m_session->serverUrl());
        if (!key.isEmpty()) bindAccount(key);
        else if (m_wasLoggedIn && !in) bindAccount({});   // signed out
    }
    if (in) {
        if (m_itemSource) {                      // downloads authenticate like the client does
            m_itemSource->setServerUrl(m_client->serverUrl());
            m_itemSource->setToken(m_client->token());
        }
        if (!m_wasLoggedIn) {
            m_catalog->refreshCoverUrls();   // a library restored from disk before the server address was known
            m_catalog->refresh();
            syncPendingEbookPositions();
        }
        evaluateRealtime();
    } else if (m_wasLoggedIn) {
        if (m_realtime) { m_realtime->stop(); m_idleTimer.stop(); }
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
    // "Mark as finished" (docs/sync.md): the user's choice wins over older server state until the server has it.
    connect(m_library, &LibraryModel::finishedRequested, this, &OrielCore::onFinishedRequested);
    connect(m_library, &QAbstractItemModel::modelReset, this, &OrielCore::reapplyFinishedMarks);   // a library refresh must not undo a queued mark
    connect(m_client, &AbsClient::finishedDelivered, this, [this](const QString &item, bool finished) {
        const qint64 sent = m_finInflight.take(item);
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        for (const QString &id : m_marks->dirtyIds()) {
            const FinishedMark m = m_marks->get(id);
            if (m.owed.contains(item) && m.finished == finished && m.setAt == sent) m_marks->delivered(id, item, now);
        }
        m_finResend.remove(item);
        syncFinishedMarks();       // a newer mark that was waiting for this answer
    });
    // The close of a just-finished book has been answered (or has failed): its mark may go out now (see onFinishedRequested).
    const auto closeAnswered = [this] {
        QTimer::singleShot(0, this, [this] { if (m_markWaitsForClose && m_backend->pendingCloses() == 0) syncFinishedMarks(); });   // after the backend counted it
    };
    connect(m_client, &AbsClient::sessionClosed, this, closeAnswered);
    connect(m_client, &AbsClient::requestFailed, this, [closeAnswered](const QString &op, const QString &, bool) { if (op == QLatin1String("close")) closeAnswered(); });
    connect(m_client, &AbsClient::finishedFailed, this, [this](const QString &item, bool retry) {
        const qint64 sent = m_finInflight.take(item);
        if (retry) {               // stays queued: network regained, sign-in or the 60 s timer sends it again
            // ...and a trigger that came while this attempt was unanswered was skipped (see syncFinishedMarks): it is owed now,
            // or a mark made as the network returned would wait for the next 60 s tick.
            if (m_finResend.remove(item)) syncFinishedMarks();
            return;
        }
        m_finResend.remove(item);
        for (const QString &id : m_marks->dirtyIds()) {
            const FinishedMark m = m_marks->get(id);
            if (m.owed.contains(item) && m.setAt == sent) {
                qWarning("sync: the server refused marking %s; the mark is dropped and the server's state returns at the next pull", qPrintable(id));
                m_marks->drop(id);
            }
        }
    });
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
    // Continue between listening and reading: this book was really listened to (an adoption nobody played from never gets here).
    if (m_writer && m_cross && m_player->hasBook()) m_cross->noteLocalAudio(id, m_player->positionSec(), finished || p >= 0.999);
    m_library->updateProgress(id, finished ? 1.0 : p, finished || p >= 0.999, QDateTime::currentMSecsSinceEpoch() + m_client->skewMs());
}

void OrielCore::onFinishedRequested(const QString &bookId, bool finished, const QVariantMap &plan)
{
    if (!m_writer) return;
    const BookSummary *b = m_library->findBook(bookId);
    if (!b) return;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    FinishedMark m;
    m.id = bookId;
    m.finished = finished;
    m.audioId = b->hasAudio ? bookId : QString();
    m.ebookId = b->ebookFormat.isEmpty() ? QString() : m_library->ebookItemIdOf(bookId);
    m.positionSec = m.audioId.isEmpty() ? -1 : plan.value(QStringLiteral("positionSec"), -1).toDouble();
    m.durationSec = b->durationSec;
    m.ebookFraction = m.ebookId.isEmpty() ? -1 : plan.value(QStringLiteral("ebookFraction"), -1).toDouble();
    m.setAt = now;
    if (!m.valid()) return;
    // The loaded book is closed first (R3P-10): its session would otherwise report the old position after the mark and the server
    // would take the book as unfinished again. The close goes out before the mark, and the mark's position replaces what it queued.
    if (finished && m_player->hasBook() && !m.audioId.isEmpty() && m_player->bookId() == m.audioId) {
        m_player->stop();
        // Issued first is not delivered first: the close and the PATCH below travel on separate connections and a server may handle
        // the PATCH ahead of the close, which would then put the old position back over the mark. The mark waits for the close's answer.
        m_markWaitsForClose = m_backend->pendingCloses() > 0;
    }
    m_marks->put(m);
    qInfo("sync: mark book=%s %s (queued)", qPrintable(bookId), finished ? "finished" : "not finished");
    // The queue of positions must not undo it: a position we still owe the server, or a reading position that carries its own
    // finished flag, now agrees with the mark. The baseline of the audio store is the value the PATCH below will set.
    if (m_audioSync && !m.audioId.isEmpty() && m.positionSec >= 0 && m_audioSync->store()->has(m.audioId))
        m_audioSync->store()->adopt(m.audioId, m.positionSec, now);
    if (m_pending && !m.ebookId.isEmpty()) {
        EbookPosition e = m_pending->get(m.ebookId);
        if (e.valid() && e.dirty) { e.finished = finished ? 1 : 0; if (m.ebookFraction >= 0) e.fraction = m.ebookFraction; m_pending->put(e); }
    }
    if (finished && m_player->hasBook() && m_player->playing() && (m_player->bookId() == m.audioId)) m_player->pause();
    syncFinishedMarks();
}

void OrielCore::syncFinishedMarks()
{
    if (!m_writer || !m_session->loggedIn() || !m_client->hasToken()) return;
    if (m_markWaitsForClose) {
        if (m_backend->pendingCloses() > 0) return;   // the answer of the close re-runs this
        m_markWaitsForClose = false;
    }
    for (const QString &id : m_marks->dirtyIds()) {
        const FinishedMark m = m_marks->get(id);
        for (const QString &item : m.owed) {
            if (m_finInflight.contains(item)) { m_finResend.insert(item); continue; }   // its answer re-runs this (also after a failure)
            m_finInflight.insert(item, m.setAt);
            m_client->patchFinished(item, m.finished, item == m.audioId ? m.positionSec : -1, m.durationSec,
                                    item == m.ebookId ? m.ebookFraction : -1);
        }
    }
}

// Re-applies the marks that still guard their book on top of the library (a refresh just replaced it with server state).
void OrielCore::reapplyFinishedMarks()
{
    if (m_reapplying || !m_writer || !m_marks) return;
    m_reapplying = true;
    for (const FinishedMark &m : m_marks->guardingAll(QDateTime::currentMSecsSinceEpoch())) {
        double list = m.finished ? 1.0 : 0.0;
        if (!m.finished) list = m.positionSec >= 0 && m.durationSec > 0 ? m.positionSec / m.durationSec : std::max(0.0, m.ebookFraction);
        m_library->setFinishedState(m.id, m.finished, list, m.ebookFraction);
    }
    m_reapplying = false;
}

void OrielCore::syncPendingEbookPositions()
{
    if (!m_writer || !m_session->loggedIn() || !m_client->hasToken()) return;
    syncFinishedMarks();
    for (const QString &id : m_pending->dirtyIds()) {
        m_client->syncEbookProgress(m_pending->get(id));
    }
}

Snapshot OrielCore::buildBrowseSnapshot() const
{
    SnapshotInput in;
    in.books = m_library->allBooks();
    for (const BookSummary &b : in.books) {
        // After an offline start the client's progress cache is empty: the library (possibly the cached copy) has the time too.
        const qint64 t = std::max(m_client->progressFor(b.bookId).lastUpdate, b.lastUpdate);
        if (t > 0) in.lastListened.insert(b.bookId, t);
    }
    QSet<QString> inCatalog;
    for (const BookSummary &b : std::as_const(in.books)) inCatalog.insert(b.bookId);
    for (const QString &id : m_dlManager->bookIds()) {
        if (!m_dlManager->isDownloaded(id)) continue;
        in.downloaded << id;
        if (inCatalog.contains(id)) continue;
        // Offline-first: the catalog may be empty or stale (failed sync, offline start); the download kept what the car list needs.
        const DownloadInfo d = m_dlManager->info(id);
        BookSummary b;
        b.bookId = id;
        b.title = d.title.isEmpty() ? id : d.title;
        b.author = d.author;
        b.narrator = d.narrator;
        b.durationSec = d.durationSec;
        b.hasAudio = true;
        const double known = std::max(m_client->progressFor(id).currentSec, 0.0);
        if (b.durationSec > 0 && known > 0) b.progress = std::min(1.0, known / b.durationSec);
        in.downloadedExtra.push_back(b);
    }
    in.generatedAt = QDateTime::currentMSecsSinceEpoch();
    return buildSnapshot(in);
}

bool OrielCore::writeBrowseSnapshot()
{
    if (!m_opts.browseSnapshot || !mayWrite("browse.json")) return false;
    // Never replace a snapshot that has a tree with an empty one (signed out, or before the first load).
    auto anyDownloaded = [this] {
        for (const QString &id : m_dlManager->bookIds()) if (m_dlManager->isDownloaded(id)) return true;
        return false;
    };
    // Downloaded books keep it worth writing: the Downloads tab lists them without the catalog.
    if (m_library->totalCount() == 0 && QFile::exists(snapshotPath()) && !anyDownloaded()) return false;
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

void OrielCore::playWithContinuity()
{
    if (!m_player->hasBook() || m_player->playing()) return;                      // a playing book is never moved
    if (m_resumePending) return;                                                  // a second press while the position is being worked out
    const QString id = m_player->bookId();
    const CrossResult r = (m_cross && m_cross->enabled() && m_cross->hasConverter()) ? m_cross->resolveNow(id) : CrossResult();
    if (!(r.convert && r.winner == Format::Ebook)) { m_player->play(); return; }
    qInfo("continue: play button, the ebook is newer, converting book=%s", qPrintable(id));
    m_resumePending = true;
    const quint64 gen = ++m_resumeGen;
    m_cross->requestAudioPosition(id, r.ebookLocation, [this, id, gen](bool ok, double sec, const QString &chapter) {
        m_resumePending = false;
        if (gen != m_resumeGen || !m_player->hasBook() || m_player->bookId() != id) return;   // another book, or the user stopped meanwhile
        if (m_player->playing()) { qInfo("continue: play button book=%s: already playing, not moved", qPrintable(id)); return; }
        if (ok && m_player->adoptPosition(sec))
            qInfo("continue: play button book=%s resumed from the ebook position at %.1fs (%s)", qPrintable(id), sec, qPrintable(chapter));
        else
            qInfo("continue: play button book=%s: ebook position not usable (%s), playing from the audio position", qPrintable(id), ok ? "already there" : "no conversion");
        m_player->play();
    });
}

void OrielCore::setupMediaSession()
{
    IPlatformMediaSession *ms = m_opts.mediaSessionImpl ? m_opts.mediaSessionImpl : createPlatformMediaSession(this);
    if (ms && ms->parent() != this) ms->setParent(this);
    if (!ms || !ms->start()) return;
    m_bridge = new MediaSessionBridge(m_player, ms, this);
    m_bridge->setPlayGate([this] {
        if (!m_cross || !m_cross->enabled() || !m_cross->hasConverter() || !m_player->hasBook()) return false;
        const CrossResult r = m_cross->resolveNow(m_player->bookId());
        if (!(r.convert && r.winner == Format::Ebook)) return false;
        playWithContinuity();
        return true;
    });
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


// ---- cross-device position sync (docs/sync.md) ----

bool OrielCore::busy() const { return m_visible || m_player->playing(); }

void OrielCore::evaluateRealtime()
{
    if (!m_realtime) return;
    if (!m_session->loggedIn()) { m_realtime->stop(); m_idleTimer.stop(); return; }
    if (m_opts.idleDisconnectMs <= 0 || busy()) {
        m_idleTimer.stop();
        if (!m_realtime->isRunning()) { qInfo("realtime: starting"); m_realtime->start(); }
    } else if (!m_idleTimer.isActive() && m_realtime->isRunning()) {
        m_idleTimer.start(m_opts.idleDisconnectMs);   // went idle: the socket may stay a while for a quick glance at the car
    }
}

void OrielCore::noteForeground(bool visible)
{
    m_visible = visible;
    if (m_cast) m_cast->noteForeground(visible);
    evaluateRealtime();
    if (visible) catchUp("foreground");
}

void OrielCore::noteCarConnected()
{
    qInfo("sync: car connected");
    if (m_realtime && m_session->loggedIn()) {
        if (!m_realtime->isRunning()) m_realtime->start();
        if (m_opts.idleDisconnectMs > 0 && !busy()) m_idleTimer.start(m_opts.idleDisconnectMs);
    }
    catchUp("car");
}

void OrielCore::noteNetworkRegained()
{
    if (!m_writer || !m_session->loggedIn() || !m_client->hasToken()) return;
    qInfo("sync: network regained, uploading the queue and catching up");
    // A start without the server leaves the cached library (or an error) in place for good: reload it now (R3P-20).
    if (m_catalog && !m_catalog->loading() && (m_catalog->fromCache() || !m_catalog->error().isEmpty())) m_catalog->refresh();
    if (m_audioSync) m_audioSync->syncAll();   // now, not on the 60 s timer or the job scheduler
    syncPendingEbookPositions();
    if (m_realtime) {
        if (m_realtime->isRunning()) m_realtime->reconnectNow();
        else evaluateRealtime();
    }
    catchUp("network");
}

void OrielCore::catchUp(const char *why)
{
    if (!m_writer || !m_session->loggedIn() || !m_client->hasToken()) return;
    if (m_pulling) { m_pullAgain = true; return; }
    m_pulling = true;
    m_pullWhy = why;
    qInfo("sync: catch-up pull (%s)", why);
    m_client->pullProgress();
}

void OrielCore::onPulled(const QHash<QString, BookProgress> &all, const char *source, bool updateCache)
{
    if (!m_writer) return;
    if (m_cross) m_cross->store()->beginBatch();   // one write of the continue-between-formats file for the whole pull
    for (auto it = all.constBegin(); it != all.constEnd(); ++it) {
        if (updateCache && !(m_marks && m_marks->guarding(it.key(), QDateTime::currentMSecsSinceEpoch()).valid()))
            m_client->noteRemoteProgress(it.key(), it.value());
        applyRemoteProgress(it.key(), it.value(), source, {}, true);
    }
    if (m_cross) m_cross->store()->endBatch();
    if (m_audioSync) m_audioSync->store()->flush();
}

void OrielCore::setExtraHeaders(const QString &lines)
{
    const AbsClient::Headers h = AbsClient::parseHeaderLines(lines);
    m_client->setExtraHeaders(h);
    if (m_itemSource) m_itemSource->setExtraHeaders(h);
    if (lines.trimmed().isEmpty()) m_settings->remove(QStringLiteral("network/extraHeaders"));
    else m_settings->setValue(QStringLiteral("network/extraHeaders"), lines);
    if (m_realtime && m_realtime->isRunning()) m_realtime->reconnectNow();
}

void OrielCore::setServerMark(const QString &bookId, double sec, const QString &device)
{
    if (sec < 0) m_serverMarks.remove(bookId);
    else m_serverMarks.insert(bookId, {sec, device});
    if (m_player->hasBook() && m_player->bookId() == bookId) m_player->setServerPosition(bookId, sec, device);
}

void OrielCore::applyRemoteProgress(const QString &id, const BookProgress &bp, const char *source, const QString &device, bool batch)
{
    if (!m_writer || id.isEmpty()) return;
    QScopedValueRollback<bool> inApply(m_inApplyRemote, true);
    if (m_marks && m_marks->guarding(id, QDateTime::currentMSecsSinceEpoch()).valid()) {
        // The user marked this book (not) finished and the server may not have it yet (or only just): its row is older than that choice.
        qInfo("sync: %s book=%s ignored, a finished mark is guarding it", source, qPrintable(id));
        return;
    }
    if (!batch) m_client->noteRemoteProgress(id, bp);   // a pull replaced the cache as a whole already
    if (m_cross) m_cross->observeRow(id, bp);           // which format moved last (continue between listening and reading)
    const BookSummary *known = m_library->findBook(id);
    const bool ebookOnly = known && !known->hasAudio;
    const bool loaded = m_player->hasBook() && m_player->bookId() == id;
    const bool playing = loaded && m_player->playing();

    if (!ebookOnly && m_audioSync) {
        const auto r = m_audioSync->applyRemote(id, bp.currentSec, bp.lastUpdate, source, playing, m_player->positionSec(), !batch);
        if (r.action == AudioPositionSync::RemoteResult::Adopted || (r.action == AudioPositionSync::RemoteResult::NoChange && !playing)) {
            if (known && (std::fabs(known->progress - bp.progress) > 0.0005 || known->isFinished != bp.isFinished || bp.lastUpdate > known->lastUpdate))
                m_library->updateProgress(id, bp.progress, bp.isFinished, bp.lastUpdate);
        }
        bool followed = false;
        if (r.action == AudioPositionSync::RemoteResult::Adopted && loaded && !playing && m_player->followRemotePosition(r.usedSec)) {
            followed = true;
            qInfo("sync: %s book=%s loaded and paused here, moved to %.1f", source, qPrintable(id), r.usedSec);
            m_player->postNotice(tr("Position updated from %1").arg(device.isEmpty() ? tr("another device") : device));
        }
        // The marker: the server holds bp.currentSec unless this device took it or is about to overwrite it with a newer position
        // of its own (KeptLocal uploads; an echo while playing is our own sync).
        const bool ours = followed || r.action == AudioPositionSync::RemoteResult::KeptLocal
                          || (playing && r.action == AudioPositionSync::RemoteResult::NoChange);
        if (ours) clearServerMark(id);
        else setServerMark(id, bp.currentSec, device);
    }

    if (!bp.ebookLocation.isEmpty() && m_pending) {
        const EbookPosition local = m_pending->get(id);
        bool adopt = false;
        if (local.valid() && local.dirty) {
            const auto d = EbookPendingStore::decide(local, bp.ebookLocation, bp.lastUpdate, m_client->skewMs());
            qInfo("sync: %s ebook book=%s server moved, local unsynced -> %s", source, qPrintable(id),
                  d == EbookPendingStore::Decision::UseServer ? "adopt server" : d == EbookPendingStore::Decision::AlreadyEqual ? "already equal" : "upload ours");
            if (d == EbookPendingStore::Decision::UseServer) adopt = true;
            else if (d == EbookPendingStore::Decision::AlreadyEqual) m_pending->markSynced(id, local.cfi);
            else syncPendingEbookPositions();
        } else if (!local.valid() || local.cfi != bp.ebookLocation) {
            adopt = true;
            qInfo("sync: %s ebook book=%s adopted the server's reading position", source, qPrintable(id));
        }
        if (adopt) {
            EbookPosition p;
            p.id = id; p.cfi = bp.ebookLocation; p.fraction = bp.ebookProgress; p.finished = -1;
            p.savedAt = bp.lastUpdate > 0 ? bp.lastUpdate - m_client->skewMs() : QDateTime::currentMSecsSinceEpoch();
            m_pending->put(p);
            m_pending->markSynced(id, p.cfi);
            emit ebookFollowed(id, p.cfi, p.fraction);
        }
        if (ebookOnly) m_library->updateProgress(id, bp.ebookProgress, bp.isFinished, bp.lastUpdate);
        else m_library->updateEbookProgress(id, bp.ebookProgress);
    }
}

} // namespace abp
