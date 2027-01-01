// SPDX-License-Identifier: MIT
#include "remote_app_context.h"
#include "api/ebook_pending.h"
#include <QQmlContext>

namespace abp::remote {

RemoteAppContext::RemoteAppContext(const CoreClient::Options &opts, QObject *parent) : QObject(parent)
{
    m_core = new CoreClient(opts, this);
    m_abs = new AbsClient(this);
    m_reader = new ReaderController(ReaderController::Options{}, this);

    // The gateway's ebook sync profile and the login an invite or Refetch delivered (the core has no reader).
    connect(m_core->session(), &RemoteSession::profileReceived, m_reader, &ReaderController::gatewayProfile);
    connect(m_core->session(), &RemoteSession::bookbridgeReceived, m_reader, &ReaderController::applyInvite);
    connect(m_reader, &ReaderController::managedLoginRejected, m_core->session(), &RemoteSession::gatewayRefetchCredentials);   // a rotated key: ask again (once)
    connect(m_reader, &ReaderController::adoptLoginWanted, m_core->session(), &RemoteSession::gatewayRefetchCredentials);   // an adopted account: same call, no UI

    // The UI's own AbsClient never signs in and never refreshes: it holds what the core handed over.
    connect(m_core->session(), &RemoteSession::changed, this, &RemoteAppContext::configureAbs);
    connect(m_core, &CoreClient::tokenReceived, this, &RemoteAppContext::configureAbs);
    connect(m_abs, &AbsClient::requestFailed, this, [this](const QString &, const QString &, bool authFailed) {
        if (authFailed) m_core->reportUnauthorized();
    });

    // The core asks for a conversion when a media button starts a book whose ebook position is newer (OrielCore::playWithContinuity):
    // the word map and the reader are here. Tags "core:" are the core's; the UI's own (Continuity.qml) never start that way.
    connect(m_core->cross(), &RemoteCross::convertRequested, m_reader, [this](const QString &tag, const QString &bookId, const QString &cfi) {
        m_reader->convertPosition(tag, bookId, true, cfi, 0);
    });
    connect(m_reader, &ReaderController::positionConverted, this, [this](const QString &token, const QVariantMap &r) {
        if (token.startsWith(QLatin1String("core:")))
            m_core->cross()->convertAnswer(token, r.value(QStringLiteral("ok")).toBool(), r.value(QStringLiteral("sec")).toDouble(), r.value(QStringLiteral("chapter")).toString());
    });

    RemotePlayer *p = m_core->player();
    connect(p, &RemotePlayer::bookIdChanged, m_reader, [this, p] { m_reader->probe(p->bookId()); });
    connect(p, &RemotePlayer::chaptersChanged, this, &RemoteAppContext::syncChapters);
    connect(m_core->model(QStringLiteral("chapters")), &QAbstractItemModel::modelReset, this, &RemoteAppContext::syncChapters);
    connect(p, &RemotePlayer::positionChanged, m_reader, [this, p] { m_reader->onAudioPosition(p->positionSec()); });
    connect(m_reader, &ReaderController::seekRequested, p, &RemotePlayer::seek);

    // Ebooks: the position check first, then the file; the reading position goes straight to the server (ebooks only).
    m_authTimer.setSingleShot(true);
    m_authTimer.setInterval(15000);
    connect(&m_authTimer, &QTimer::timeout, this, [this] {
        const QString id = m_authWaiting;
        m_authWaiting.clear();
        if (!id.isEmpty()) m_reader->onEbookFailed(id, m_authError);   // the core could not renew the session either
    });
    connect(m_core, &CoreClient::tokenReceived, this, [this] {
        if (m_authWaiting.isEmpty() || m_core->authToken().isEmpty() || m_core->authToken() == m_failedToken) return;
        const QString id = m_authWaiting;
        m_authWaiting.clear();
        m_authTimer.stop();
        m_openingEbook = id;
        m_abs->fetchEbookPosition(id);      // (configureAbs ran first: this client holds the renewed token)
    });
    connect(m_reader, &ReaderController::ebookRequested, this, [this](const QString &id) {
        m_authWaiting.clear();
        m_authRetried.clear();
        m_authTimer.stop();
        m_openingEbook = id;
        m_abs->fetchEbookPosition(id);
    });
    connect(m_abs, &AbsClient::ebookPositionFetched, this, [this](const QString &id, bool) {
        if (id == m_openingEbook) m_abs->fetchEbook(id);
    });
    connect(m_abs, &AbsClient::ebookReady, m_reader, [this](const QString &id, const QByteArray &epub) {
        const BookProgress bp = m_abs->progressFor(id);
        m_reader->onEbookData(id, epub, EbookPendingStore::startLocation({}, bp.ebookLocation, bp.lastUpdate, true, m_abs->skewMs()));
    });
    connect(m_abs, &AbsClient::requestFailed, m_reader, [this](const QString &op, const QString &err, bool authFailed) {
        if (op != QLatin1String("ebook")) return;
        const QString id = m_reader->currentEbookId();
        if (authFailed && !id.isEmpty() && m_authRetried != id) {   // once per opening: the token had probably just expired
            m_authRetried = id;
            m_authWaiting = id;
            m_authError = err;
            m_failedToken = m_core->authToken();
            m_authTimer.start();
            return;
        }
        m_reader->onEbookFailed(id, err);
    });
    connect(m_reader, &ReaderController::progressChanged, m_abs, [this](const QString &id, const QString &cfi, double fraction, bool finished) {
        m_abs->saveEbookProgress(id, cfi, fraction, finished ? 1 : -1);
        LibraryModel *lib = m_core->library();
        if (lib->isEbookOnly(id)) lib->updateProgress(id, fraction, finished);
        else lib->updateEbookProgress(id, fraction);
    });
}

void RemoteAppContext::configureAbs()
{
    const QString url = m_core->session()->serverUrl();
    if (!url.isEmpty() && m_abs->serverUrl() != QUrl(url)) m_abs->setServerUrl(QUrl(url));
    m_abs->setToken(m_core->authToken());
}

void RemoteAppContext::syncChapters()
{
    QVector<AudioChapter> chs;
    const auto *m = qobject_cast<RowsModel *>(m_core->player()->chapters());
    for (int i = 0; m && i < m->rowCount(); ++i) {
        const QVariantMap c = m->get(i);
        chs.push_back({c.value(QStringLiteral("title")).toString(), c.value(QStringLiteral("startSec")).toDouble()});
    }
    m_reader->setAudioChapters(chs);
}

void RemoteAppContext::publish(QQmlContext *ctx)
{
    ctx->setContextProperty(QStringLiteral("session"), m_core->session());
    ctx->setContextProperty(QStringLiteral("library"), m_core->library());
    ctx->setContextProperty(QStringLiteral("player"), m_core->player());
    ctx->setContextProperty(QStringLiteral("downloads"), m_core->downloads());
    ctx->setContextProperty(QStringLiteral("reader"), m_reader);
    ctx->setContextProperty(QStringLiteral("cross"), m_core->cross());
    ctx->setContextProperty(QStringLiteral("sync"), m_core->sync());
    ctx->setContextProperty(QStringLiteral("cast"), m_core->cast());
}

} // namespace abp::remote
