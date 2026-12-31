// SPDX-License-Identifier: MIT
// OrielCore: every backend object of the app, with no QML and no QtQuick/QtGui API. Constructible with a plain
// QCoreApplication, so the Android playback service can host it with no Activity (docs/mobile/android-design.md,
// section 15) and tests can build it without a GUI. AppContext (app_context.h) is the thin QML-facing glue that owns one.
//
// SINGLE-WRITER RULE. Exactly one OrielCore per data directory is "the writer". The writer, and only the writer:
//   - uploads audio progress and listening sessions (PlayerController -> OfflineBackend -> AbsClient),
//   - holds the auth token and refreshes or drops it on a 401 (a UI client asks authToken() and reports a 401 back),
//   - writes the persisted catalog (catalog.json), the browse snapshot (browse.json) and uploads pending ebook
//     positions.
// Other processes (the Android UI process) construct their core with `singleWriter = Enforce` and, when the writer lock is
// held elsewhere, get a read-only core: isWriter() is false, audio progress is dropped before it reaches the server,
// authToken() is empty, and nothing is written to disk. By default (desktop) the rule is not enforced across
// processes and the core is always the writer, as before.
#pragma once
#include "api/abs_client.h"
#include "api/browse_snapshot.h"
#include "api/cover_cache.h"
#include "api/ebook_pending.h"
#include "api/finished_marks.h"
#include "api/library_catalog.h"
#include "api/library_model.h"
#include "api/realtime_client.h"
#include "api/token_store.h"
#include "app_session.h"
#include "audio/playercontroller.h"
#include "downloads/abs_item_source.h"
#include "downloads/download_manager.h"
#include "downloads_controller.h"
#include "offline_backend.h"
#include "cast/cast_controller.h"
#include <memory>
#include <QObject>
#include <QSet>
#include <QSettings>
#include <QTimer>

class QLockFile;

namespace abp {

class MediaSessionBridge;
class IPlatformMediaSession;
class AudioPositionSync;
class CrossFormatService;
class ReachabilityWatcher;
class SyncNow;

struct CoreOptions {
    enum class WriterMode {
        Always,     // desktop: no cross-process lock, this core writes (default)
        Enforce     // take the writer lock in the data dir; when it is held by another process the core is read-only
    };
    IAudioOutput *output = nullptr;          // null: QtAudioOutput (owned by the player)
    ITokenStore *tokenStore = nullptr;       // null: OS keychain (Session creates it)
    QSettings *settings = nullptr;           // app state ("player/", "library/", "cache/", "offline/"); null: the default store
    QSettings *sessionSettings = nullptr;    // server url and user name; null: Session's own
    QString downloadsDir;                    // empty: DownloadManager::defaultRootDir()
    QString coversDir;                       // empty: CoverCache default
    QString dataDir;                         // catalog.json, browse.json, writer lock; empty: downloadsDir when set, else the app data dir
    // Casting (docs/cast-design.md): the player's output becomes a routing output over `output` and a Cast device. The writer core only.
    bool cast = false;
    cast::ICastDiscovery *castDiscovery = nullptr;   // null: "add by IP" only; the core does not own it
    INetworkMonitor *networkMonitor = nullptr;   // metered-network source for the Wi-Fi-only policy; null: the platform one (createNetworkMonitor); the caller keeps ownership
    IDownloadSource *downloadSource = nullptr;   // null: AbsItemSource against the signed-in server
    qint64 minFreeBytes = 0;                 // headroom DownloadManager keeps free on top of a book; 0: the manager's default (64 MB)
    PlayerController::Options player;
    bool mediaSession = true;                // publish to MPRIS / Now Playing / SMTC
    IPlatformMediaSession *mediaSessionImpl = nullptr;   // use this instead of createPlatformMediaSession() (Android: AndroidMediaSession); the core takes ownership
    bool persistCatalog = true;              // keep the merged library on disk (catalog.json) and load it at start
    bool browseSnapshot = false;             // write browse.json (Android Auto tree); the Android service turns this on
    WriterMode writerMode = WriterMode::Always;
    // Realtime channel (socket.io): follows the other devices' positions. On by default for the writer core.
    bool realtime = true;
    int idleDisconnectMs = 0;                // > 0 (Android: 10 min): close the socket when nothing is playing and no UI is visible for this long
    bool watchNetwork = true;                // react to "network regained" (QNetworkInformation); tests turn it off and call noteNetworkRegained()
    bool uiVisible = true;                   // initial foreground state (the Android service starts with no UI)
};

class OrielCore : public QObject {
    Q_OBJECT
public:
    explicit OrielCore(const CoreOptions &opts = {}, QObject *parent = nullptr);
    ~OrielCore() override;

    AbsClient *client() const { return m_client; }
    AppSession *session() const { return m_session; }
    LibraryModel *library() const { return m_library; }
    LibraryCatalog *catalog() const { return m_catalog; }
    CoverCache *covers() const { return m_covers; }
    DownloadManager *downloadManager() const { return m_dlManager; }
    DownloadsController *downloads() const { return m_downloads; }
    OfflineBackend *backend() const { return m_backend; }
    PlayerController *player() const { return m_player; }
    cast::CastController *cast() const { return m_cast; }   // null unless CoreOptions::cast
    EbookPendingStore *ebookPositions() const { return m_pending; }
    FinishedMarks *finishedMarks() const { return m_marks; }       // "Mark as finished" choices the server has not accepted yet (docs/sync.md)
    // Sends the queued "mark as finished / not finished" requests now (also runs from syncPendingEbookPositions: sign-in, 60 s, network regained).
    void syncFinishedMarks();
    CrossFormatService *cross() const { return m_cross; }
    // Start playing the loaded book the way a Play button does when no UI is in the loop (notification, headset, car, MPRIS,
    // Android Auto "play this"): when the ebook position is the most recent one (docs/sync.md "Listening and reading") and a
    // converter is registered (CrossFormatService::setConverter), the book first moves, silently, to the converted position.
    // Never moves a book that is playing. Falls back to a plain play() whenever anything is missing or slow.
    void playWithContinuity();
    SyncNow *syncNow() const { return m_syncNow; }   // user-triggered library + progress sync (docs/sync.md)
    QSettings *settings() const { return m_settings; }
    QString dataDir() const { return m_dataDir; }
    QString downloadsRoot() const { return m_dlRoot; }   // accounts/<tag>/ of the other accounts live under it
    QString catalogPath() const;
    QString snapshotPath() const;
    QString accountOwner() const { return m_owner; }   // "user@server" the stores belong to, "" when none

    // --- single writer (see the top of this file) ---
    bool isWriter() const { return m_writer; }
    // Stale time of the writer lock in ms (0: never stale because it is old); -1 when no lock is held. Read by the C2 test.
    int writerLockStaleTimeMs() const;
    // The token a UI client may use: the core's own while it is the writer, else empty. The UI never refreshes it.
    QString authToken() const { return m_writer ? m_client->token() : QString(); }
    // True when `what` may be written by this core; a read-only core logs once per call site and returns false.
    // Q_ASSERTs in debug builds when a write is attempted by a core that is not the writer.
    bool mayWrite(const char *what) const;

    // Uploads reading positions that could not be sent yet (also runs on sign-in and once a minute).
    void syncPendingEbookPositions();
    // Builds the browse snapshot from the catalog, download list and server progress.
    Snapshot buildBrowseSnapshot() const;
    // Writes browse.json now (atomic). Also runs, debounced, after a catalog load, a download change and progress
    // changes that move an item across a list boundary. False when disabled, read-only or on failure.
    bool writeBrowseSnapshot();
    // Android Auto reads covers from disk by book id (CoverProvider): make sure the books of the snapshot have one.
    void prefetchSnapshotCovers(const Snapshot &s);
    // --- cross-device position sync (docs/sync.md) ---
    RealtimeClient *realtime() const { return m_realtime; }
    AudioPositionSync *audioSync() const { return m_audioSync; }
    // One batched GET /api/me, applied through the baseline rule. `why`: "network", "foreground", "car", "socket" (log only).
    void catchUp(const char *why);
    // The network came back (or changed): upload queued positions now, reconnect the socket, catch up.
    void noteNetworkRegained();
    void noteForeground(bool visible);       // a UI became visible / hidden
    void noteCarConnected();                 // Android Auto / a car connected: the next thing is likely "press play"
    // Extra HTTP headers for a gateway in front of the server ("Name: value" per line); stored in the settings, applied to
    // HTTP, downloads and the websocket handshake. Empty clears them. No UI yet.
    void setExtraHeaders(const QString &lines);
    // A server position arrived (push or pull): the baseline rule, then the catalog, the player and the reader follow.
    void applyRemoteProgress(const QString &bookId, const BookProgress &bp, const char *source, const QString &device = {}, bool batch = false);
    // Final sync and session close; call before the event loop ends.
    void shutdown();

signals:
    void snapshotWritten();
    // The stores, downloads and caches now belong to another account (or none): objects that cache them re-read.
    void accountChanged();
    // The reading position of an ebook moved on another device and was adopted here (the open reader follows).
    void ebookFollowed(const QString &bookId, const QString &cfi, double fraction);

private:
    void onSessionChanged();
    // --- one account per set of stores (docs/sync.md "Accounts") ---
    // The queues and caches on disk (audio-positions, ebook-positions, finished-marks, cross-format, catalog, browse) belong to
    // exactly one account, `m_owner` ("user@server", also in <downloads>/accounts/owner.txt). When another account (or none)
    // becomes current, the files of the old one are moved to accounts/<tag>/ beside them and held there: they are never
    // uploaded for anyone else, and the same account signing in again gets them back.
    void bindAccount(const QString &key);
    void reconcileOwnerAtStart(const QString &initialKey);
    bool stashActive(const QString &tag, const QString &label = {});
    bool restoreStash(const QString &tag);
    void reloadStores();
    void writeTransition(const QString &from, const QString &to, const char *phase);
    void writeOwner();
    void finishTransition();
    void recoverTransition();
    void holdOfflinePositions(const QString &tag, bool hold);
    QString annotationsDir() const;
    QList<QPair<QString, QString>> accountFiles() const;   // (directory, file name) of every per-account file
    void setupMediaSession();
    void wireLibrary();
    void noteListening(bool finished);
    void onFinishedRequested(const QString &bookId, bool finished, const QVariantMap &plan);
    void reapplyFinishedMarks();
    void scheduleSnapshot();
    void evaluateRealtime();
    bool busy() const;
    void onPulled(const QHash<QString, BookProgress> &all, const char *source, bool updateCache = false);
    class WriterGuard;                       // IPlaybackBackend that drops progress for a read-only core

    CoreOptions m_opts;
    AbsClient *m_client;
    QSettings *m_settings;
    LibraryModel *m_library;
    LibraryCatalog *m_catalog;
    AppSession *m_session;
    CoverCache *m_covers;
    IDownloadSource *m_source;
    AbsItemSource *m_itemSource = nullptr;    // set when m_source is ours
    DownloadManager *m_dlManager;
    DownloadsController *m_downloads;
    OfflineBackend *m_backend;
    IPlaybackBackend *m_playBackend;          // m_backend for the writer, a guard around it otherwise
    PlayerController *m_player;
    cast::CastController *m_cast = nullptr;
    cast::RoutingAudioOutput *m_routing = nullptr;
    EbookPendingStore *m_pending = nullptr;
    FinishedMarks *m_marks = nullptr;
    QHash<QString, qint64> m_finInflight;     // item id -> setAt of the mark being sent
    bool m_markWaitsForClose = false;         // a finished mark is held back until the close of the book it stopped is answered (R3P-10)
    QSet<QString> m_finResend;                // items whose send was asked for (network regained, sign-in, timer) while one was in flight
    bool m_reapplying = false;
    bool m_moveFailed = false;      // a file or folder move of the account change did not work (R3P-19)
    bool m_inApplyRemote = false;   // applyRemoteProgress is running (its own follow step handles the player)
    // The server marker (docs/sync.md): book id -> what the server holds, as last told by the socket or a pull. Cleared when this
    // device's own position reaches the server (it holds ours then) or when this device took the server's. The loaded book's entry is
    // handed to PlayerController, which decides whether it is far enough from the position here to draw.
    struct ServerMark { double sec = -1; QString device; };
    QHash<QString, ServerMark> m_serverMarks;
    void setServerMark(const QString &bookId, double sec, const QString &device);
    void clearServerMark(const QString &bookId) { setServerMark(bookId, -1, {}); }
    CrossFormatService *m_cross = nullptr;
    SyncNow *m_syncNow = nullptr;
    quint64 m_resumeGen = 0;                  // bumps when the book changes or playback stops: a late conversion answer is dropped
    bool m_resumePending = false;
    QTimer m_pendingTimer;
    QTimer m_snapshotTimer;
    QString m_dataDir;
    QString m_dlRoot;
    QString m_owner;                          // account key the files in place belong to; empty: none
    QByteArray m_lastSnapshotKey;
    qint64 m_lastSnapshotWrite = 0;
    std::unique_ptr<QLockFile> m_lock;
    int m_flockFd = -1;   // an flock on writer.flock for the life of the core (Unix): the authoritative "a core is alive"
    bool m_writer = true;
    MediaSessionBridge *m_bridge = nullptr;
    bool m_wasLoggedIn = false;
    AudioPositionSync *m_audioSync = nullptr;
    RealtimeClient *m_realtime = nullptr;
    class StreamProxy *m_streamProxy = nullptr;   // desktop audio through the Cloudflare Access headers
    ReachabilityWatcher *m_reach = nullptr;
    QTimer m_idleTimer;
    bool m_visible = true;
    bool m_pulling = false, m_pullAgain = false;
    const char *m_pullWhy = "";
};

} // namespace abp
