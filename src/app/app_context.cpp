// SPDX-License-Identifier: MIT
#include "app_context.h"
#include "cross_format_service.h"
#include "sync_now.h"
#include <QDateTime>
#include <QFile>
#include <QGuiApplication>
#include <QQmlContext>

namespace abp {

AppContext::AppContext(const AppOptions &o, QObject *parent) : QObject(parent)
{
    m_core = new OrielCore(o, this);
    setupReader(o);
    // The media keys / MPRIS "play" of a book whose ebook position is newer (OrielCore::playWithContinuity): the reader converts.
    connect(m_reader, &ReaderController::positionConverted, m_core->cross(), [c = m_core->cross()](const QString &token, const QVariantMap &r) {
        if (token.startsWith(QLatin1String("core:"))) c->convertAnswer(token, r.value(QStringLiteral("ok")).toBool(), r.value(QStringLiteral("sec")).toDouble(), r.value(QStringLiteral("chapter")).toString());
    });
    m_core->cross()->setConverter([r = m_reader](const QString &tag, const QString &bookId, const QString &cfi) {
        r->convertPosition(tag, bookId, true, cfi, 0);
        return true;
    });
    connect(m_core, &OrielCore::ebookFollowed, m_reader, [this](const QString &id, const QString &cfi, double) { m_reader->followRemoteCfi(id, cfi); });
    // Coming back to the window: one catch-up pull for whatever the socket could not tell us (docs/sync.md).
    if (qGuiApp)
        connect(qGuiApp, &QGuiApplication::applicationStateChanged, m_core, [c = m_core](Qt::ApplicationState st) { c->noteForeground(st == Qt::ApplicationActive); });
}

AppContext::~AppContext() { shutdown(); }

void AppContext::shutdown()
{
    if (m_reader) m_reader->closeReader();
    m_core->shutdown();
}

void AppContext::publish(QQmlContext *ctx)
{
    ctx->setContextProperty(QStringLiteral("session"), session());
    ctx->setContextProperty(QStringLiteral("library"), library());
    ctx->setContextProperty(QStringLiteral("player"), player());
    ctx->setContextProperty(QStringLiteral("downloads"), downloads());
    ctx->setContextProperty(QStringLiteral("reader"), m_reader);
    ctx->setContextProperty(QStringLiteral("cross"), m_core->cross());
    ctx->setContextProperty(QStringLiteral("sync"), m_core->syncNow());
    ctx->setContextProperty(QStringLiteral("cast"), m_core->cast());   // null where the core has no casting: QML checks it
}

void AppContext::setupReader(const AppOptions &o)
{
    ReaderController::Options ro;
    ro.settings = m_core->settings();
    ro.tokenStore = o.tokenStore;
    m_reader = new ReaderController(ro, this);
    m_reader->setAsyncOpen(true);   // parsing a big EPUB must not stall the GUI thread
    m_reader->setAsyncBuild(true);  // nor must building a big chapter (R3S-6)
    connect(player(), &PlayerController::bookIdChanged, m_reader, [this] { m_reader->probe(player()->bookId()); });
    // The BookBridge cache (downloaded EPUBs, word maps) belongs to the signed-in account: drop it on the sign-out transition only
    // (not at start, before the restore has decided).
    connect(session(), &Session::changed, m_reader, [this, wasIn = false]() mutable {
        const bool in = session()->loggedIn();
        if (in) m_reader->setAccount(session()->username() + QLatin1Char('@') + session()->serverUrl());
        // through the gateway (its host is the server address) or directly on the home network: picks the profile's address
        m_reader->setViaGateway(session()->gateway()->paired() && QUrl(session()->serverUrl()).host().toLower() == QUrl(session()->gateway()->gatewayUrl()).host().toLower());
        if (wasIn && !in) m_reader->client()->clearCache();
        wasIn = in;
    });
    // The gateway's owner profile fills in the ebook sync address; the Audiobookshelf login is tried against it at sign-in (qml: offerCredentials)
    connect(session()->gateway(), &GatewayManager::profileReceived, m_reader, &ReaderController::gatewayProfile);
    // An invite (or Refetch) delivered the ebook sync login: address, user and key (keychain), no password typing
    connect(session()->gateway(), &GatewayManager::bookbridgeReceived, m_reader, &ReaderController::applyInvite);
    connect(m_reader, &ReaderController::managedLoginRejected, session(), &Session::gatewayRefetchCredentials);   // a rotated key: ask the gateway again (once)
    connect(m_reader, &ReaderController::adoptLoginWanted, session(), &Session::gatewayRefetchCredentials);   // an adopted account: same call, no UI
    connect(player(), &PlayerController::chaptersChanged, m_reader, [this] {
        QVector<AudioChapter> chs;
        const auto *cm = qobject_cast<ChapterModel *>(player()->chapters());
        if (cm)
            for (const Chapter &c : cm->chapters()) chs.push_back({c.title, c.startSec});
        m_reader->setAudioChapters(chs);
    });
    connect(player(), &PlayerController::positionChanged, m_reader, [this] { m_reader->onAudioPosition(player()->positionSec()); });
    connect(m_reader, &ReaderController::seekRequested, player(), &PlayerController::seek);

    // Ebook items: Audiobookshelf holds the file and the reading position (EPUB CFI), so the reader just asks.
    // A downloaded copy is read from disk; the position then comes from the server when it answers, else from here.
    connect(m_reader, &ReaderController::ebookRequested, this, [this](const QString &id) {
        if (!downloadManager()->ebookPath(id).isEmpty()) {
            m_localOpens.insert(id);
            client()->fetchEbookPosition(id);
        } else {
            client()->fetchEbook(id);
        }
    });
    connect(client(), &AbsClient::ebookPositionFetched, this, [this](const QString &id, bool serverAnswered) {
        if (m_localOpens.remove(id)) openLocalEbook(id, serverAnswered);
    });
    connect(client(), &AbsClient::ebookReady, m_reader, [this](const QString &id, const QByteArray &epub) {
        const BookProgress bp = client()->progressFor(id);
        m_reader->onEbookData(id, epub, EbookPendingStore::startLocation(ebookPositions()->get(id), bp.ebookLocation, bp.lastUpdate, true, client()->skewMs()));
    });
    connect(client(), &AbsClient::requestFailed, m_reader, [this](const QString &op, const QString &err, bool) {
        if (op == QLatin1String("ebook")) m_reader->onEbookFailed(m_reader->currentEbookId(), err);
    });
    connect(m_reader, &ReaderController::progressChanged, client(), [this](const QString &id, const QString &cfi, double fraction, bool finished) {
        // Kept on disk first: if the server cannot be reached the position still survives and is uploaded later.
        ebookPositions()->put({id, cfi, fraction, finished ? 1 : -1, QDateTime::currentMSecsSinceEpoch(), true});
        client()->saveEbookProgress(id, cfi, fraction, finished ? 1 : -1);
        m_core->cross()->noteLocalEbook(id, cfi, finished);   // read here: counts as the most recent move of the ebook
        // ebook-only entries show reading progress as their progress; entries with audio keep it next to the audio's
        if (library()->isEbookOnly(id)) library()->updateProgress(id, fraction, finished);
        else library()->updateEbookProgress(id, fraction);
    });
    connect(client(), &AbsClient::ebookProgressDelivered, ebookPositions(), &EbookPendingStore::markSynced);
    connect(client(), &AbsClient::ebookBaseline, ebookPositions(), &EbookPendingStore::setBaseline);
    connect(client(), &AbsClient::ebookPositionSuperseded, ebookPositions(), [this](const QString &id) {
        const BookProgress bp = client()->progressFor(id);
        EbookPosition p = ebookPositions()->get(id);                       // the newer position from the other device is the truth now
        p.cfi = bp.ebookLocation; p.fraction = bp.ebookProgress; p.savedAt = bp.lastUpdate;
        ebookPositions()->put(p);
        ebookPositions()->markSynced(id, p.cfi);
    });
}

void AppContext::openLocalEbook(const QString &id, bool serverAnswered)
{
    QFile f(downloadManager()->ebookPath(id));
    if (!f.open(QIODevice::ReadOnly)) { client()->fetchEbook(id); return; }   // the file vanished: fall back to the server
    const QByteArray epub = f.readAll();
    const BookProgress bp = client()->progressFor(id);
    m_reader->onEbookData(id, epub, EbookPendingStore::startLocation(ebookPositions()->get(id), bp.ebookLocation, bp.lastUpdate, serverAnswered, client()->skewMs()));
}

} // namespace abp
