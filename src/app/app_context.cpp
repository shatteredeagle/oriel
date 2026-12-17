// SPDX-License-Identifier: MIT
#include "app_context.h"
#include "audio/platform/mediasession.h"
#include "audio/platform/mediasessionbridge.h"
#include "audio/qtaudiooutput.h"
#include <QEventLoop>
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
    m_dlManager = new DownloadManager(m_source, o.downloadsDir.isEmpty() ? DownloadManager::defaultRootDir() : o.downloadsDir, this);
    m_downloads = new DownloadsController(m_dlManager, m_client, m_covers, m_settings, this);
    m_backend = new OfflineBackend(m_client, m_dlManager, m_settings, this);

    m_player = new PlayerController(m_backend, o.output ? o.output : new QtAudioOutput(this), o.player, this);
    m_player->setBookmarkClient(m_client);
    m_player->setSettings(m_settings);

    connect(m_session, &Session::changed, this, &AppContext::onSessionChanged);
    connect(m_session, &Session::loggingOut, m_player, &PlayerController::stop);   // final sync needs the token
    if (o.mediaSession) setupMediaSession();
}

AppContext::~AppContext() { shutdown(); }

void AppContext::shutdown()
{
    if (!m_player) return;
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
}

void AppContext::onSessionChanged()
{
    const bool in = m_session->loggedIn();
    if (in) {
        if (m_itemSource) {                      // downloads authenticate like the client does
            m_itemSource->setServerUrl(m_client->serverUrl());
            m_itemSource->setToken(m_client->token());
        }
        if (!m_wasLoggedIn) m_catalog->refresh();
    } else if (m_wasLoggedIn) {
        m_player->stop();
        m_library->setBooks({});
        if (m_itemSource) m_itemSource->setToken({});
    }
    m_wasLoggedIn = in;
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
