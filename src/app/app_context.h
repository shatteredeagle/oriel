// SPDX-License-Identifier: MIT
// Builds and connects every backend object the UI uses, so main.cpp and the end-to-end test run the
// same wiring: AbsClient, Session (+ library switcher), LibraryModel/Catalog, CoverCache, downloads,
// the offline-aware playback backend, PlayerController and the OS media session.
#pragma once
#include "api/abs_client.h"
#include "api/cover_cache.h"
#include "api/ebook_pending.h"
#include "api/library_catalog.h"
#include "api/library_model.h"
#include "api/token_store.h"
#include "app_session.h"
#include "audio/playercontroller.h"
#include "downloads/abs_item_source.h"
#include "downloads/download_manager.h"
#include "downloads_controller.h"
#include "offline_backend.h"
#include "reader/reader_controller.h"
#include <QObject>
#include <QSet>
#include <QSettings>
#include <QTimer>

class QQmlContext;

namespace abp {

class MediaSessionBridge;

struct AppOptions {
    IAudioOutput *output = nullptr;          // null: QtAudioOutput (owned by the player)
    ITokenStore *tokenStore = nullptr;       // null: OS keychain (Session creates it)
    QSettings *settings = nullptr;           // app state ("player/", "library/", "cache/", "offline/"); null: the default store
    QSettings *sessionSettings = nullptr;    // server url and user name; null: Session's own
    QString downloadsDir;                    // empty: DownloadManager::defaultRootDir()
    QString coversDir;                       // empty: CoverCache default
    IDownloadSource *downloadSource = nullptr;   // null: AbsItemSource against the signed-in server
    PlayerController::Options player;
    bool mediaSession = true;                // publish to MPRIS / Now Playing / SMTC
};

class AppContext : public QObject {
    Q_OBJECT
public:
    explicit AppContext(const AppOptions &opts = {}, QObject *parent = nullptr);
    ~AppContext() override;

    AbsClient *client() const { return m_client; }
    AppSession *session() const { return m_session; }
    LibraryModel *library() const { return m_library; }
    LibraryCatalog *catalog() const { return m_catalog; }
    CoverCache *covers() const { return m_covers; }
    DownloadManager *downloadManager() const { return m_dlManager; }
    DownloadsController *downloads() const { return m_downloads; }
    PlayerController *player() const { return m_player; }
    ReaderController *reader() const { return m_reader; }
    EbookPendingStore *ebookPositions() const { return m_pending; }
    // Uploads reading positions that could not be sent yet (also runs on sign-in and once a minute).
    void syncPendingEbookPositions();

    // Context properties: session, library, player, downloads, reader.
    void publish(QQmlContext *ctx);
    // Final sync and session close; call before the event loop ends.
    void shutdown();

private:
    void onSessionChanged();
    void setupMediaSession();
    void setupReader(const AppOptions &o);
    void openLocalEbook(const QString &id, bool serverAnswered);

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
    PlayerController *m_player;
    ReaderController *m_reader;
    EbookPendingStore *m_pending = nullptr;
    QSet<QString> m_localOpens;               // ebooks opened from a download, waiting for the saved position
    QTimer m_pendingTimer;
    MediaSessionBridge *m_bridge = nullptr;
    bool m_wasLoggedIn = false;
};

} // namespace abp
