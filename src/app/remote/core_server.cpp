// SPDX-License-Identifier: MIT
#include "core_server.h"
#include "cross_format_service.h"
#include "sync_now.h"
#include "api/request_gate.h"
#include <QAbstractItemModel>
#include <QCryptographicHash>
#include <QDateTime>
#include <QLocalSocket>
#include <QMetaMethod>
#include <QMetaProperty>
#include <QRandomGenerator>

namespace abp::remote {

struct CoreServer::Peer {
    QLocalSocket *sock = nullptr;
    FrameDecoder dec;
    bool hello = false;
    bool visible = false;
    bool synced = false;
    int proto = 0;
    qint64 lastHot = -kHotIntervalMs;
    QHash<QString, QJsonValue> props;                  // last value sent, "object.property"
    QHash<QString, Rows> rows;                         // last rows sent per model
    QVector<QJsonObject> books;
    bool booksSent = false;
};

namespace {
QJsonValue toJson(const QVariant &v)
{
    if (v.metaType() == QMetaType::fromType<QUrl>()) return stripToken(v.toUrl()).toString(QUrl::FullyEncoded);
    return QJsonValue::fromVariant(v);
}
}

CoreServer::CoreServer(OrielCore *core, QObject *parent) : QObject(parent), m_core(core)
{
    m_epoch = QRandomGenerator::system()->generate64();
    m_clock.start();
    m_server.setSocketOptions(QLocalServer::UserAccessOption);
    connect(&m_server, &QLocalServer::newConnection, this, &CoreServer::onNewConnection);
    m_hotTimer.setSingleShot(true);
    connect(&m_hotTimer, &QTimer::timeout, this, [this] { flush(); });
    setupMirrors();
    m_lastTokenHash = QCryptographicHash::hash(m_core->authToken().toUtf8() + accessKey().toUtf8(), QCryptographicHash::Sha256);
}

CoreServer::~CoreServer() { close(); }

bool CoreServer::listen(const QString &name)
{
    QLocalServer::removeServer(name);   // a stale socket file from a crashed core; a live core would have been connected instead
    return m_server.listen(name);
}

void CoreServer::close()
{
    m_server.close();
    // Tell every client, then drop the connections now: a late `disconnected` must not reach a half-destroyed server.
    const QVector<Peer *> peers = std::move(m_peers);
    m_peers.clear();
    for (Peer *p : peers) {
        send(p, {{"t", "bye"}});
        p->sock->flush();
        p->sock->disconnect(this);
        p->sock->disconnectFromServer();
        p->sock->deleteLater();
        delete p;
    }
    if (!peers.isEmpty()) emit clientDisconnected();
}

int CoreServer::clientCount() const
{
    int n = 0;
    for (const Peer *p : m_peers) n += p->hello;
    return n;
}

bool CoreServer::anyClientVisible() const
{
    for (const Peer *p : m_peers)
        if (p->hello && p->visible) return true;
    return false;
}

void CoreServer::watch(QObject *obj, const QStringList &props)
{
    const QMetaObject *mo = obj->metaObject();
    const QMetaMethod slot = metaObject()->method(metaObject()->indexOfSlot("scheduleFlush()"));
    for (const QString &name : props) {
        const int pi = mo->indexOfProperty(name.toLatin1());
        if (pi < 0) { qWarning("remote: %s has no property %s", mo->className(), qPrintable(name)); continue; }
        const QMetaMethod sig = mo->property(pi).notifySignal();
        if (!sig.isValid() || m_wired[obj].contains(sig.methodIndex())) continue;
        m_wired[obj].insert(sig.methodIndex());
        connect(obj, sig, this, slot);
    }
}

void CoreServer::setupMirrors()
{
    PlayerController *pl = m_core->player();
    PropMirror player{"player", pl,
        {"hasBook", "title", "author", "narrator", "coverUrl", "chapterTitle", "chapterIndex", "chapterCount", "positionSec",
         "durationSec", "chapterStartSec", "chapterEndSec", "rate", "volume", "muted", "playing", "buffering",
         "sleepRemainingSec", "error", "notice", "loading", "bookId", "defaultSleepMinutes", "headsetMode", "skipBackSec", "skipForwardSec",
         "pauseOnUnplug", "defaultRate", "serverPositionSec", "serverDevice", "eqPreset", "eqSupported"},
        {"positionSec"},
        {"loadBook", "togglePlay", "play", "pause", "seek", "skip", "setRate", "toggleMute", "nextChapter", "prevChapter",
         "seekToChapter", "startSleep", "startSleepEndOfChapter", "cancelSleep", "addBookmark", "removeBookmark",
         "renameBookmark", "stop", "loadBookParked", "adoptPosition", "undoAdoption"},
        {"volume", "muted", "defaultSleepMinutes", "headsetMode", "skipBackSec", "skipForwardSec", "pauseOnUnplug", "defaultRate", "eqPreset"}};
    PropMirror session{"session", m_core->session(),
        {"serverUrl", "username", "loggedIn", "error", "busy", "ready", "currentLibraryId", "remoteAccessConfigured", "remoteAccessHint",
         "remoteAccessBlocked", "remoteAccessError", "gatewayJson", "probeJson"}, {},
        {"login", "logout", "restore", "cancelRestore", "selectLibrary", "setRemoteAccess", "clearRemoteAccess", "gatewayRequestAccess", "gatewayCancel",
         "gatewayClaim", "gatewayForget", "gatewayRetry", "gatewayRedeemInvite", "gatewayInvitePassword", "gatewayInviteRetry", "gatewayRefetchCredentials", "gatewayApprove", "gatewayRefreshDevices", "gatewayDeny", "gatewayRevoke", "probeServer", "probeReset"}, {}};
    PropMirror downloads{"downloads", m_core->downloads(),
        {"count", "totalBytes", "activeCount", "revision", "cacheBytes", "cacheLimitMB", "freeBytes", "deviceBytes", "wifiOnly", "waitingForWifi"}, {},
        {"download", "cancel", "pause", "resume", "pauseAll", "retryFailed", "remove", "removeAll", "clearCache"}, {"cacheLimitMB", "wifiOnly"}};
    PropMirror catalog{"catalog", m_core->catalog(),
        {"currentLibraryId", "currentLibraryName", "currentIndex", "loading", "error", "fromCache", "preferredLibraryId"}, {},
        {"refresh", "selectLibrary", "selectIndex", "reloadItems"}, {"preferredLibraryId"}};
    // The book list is the `books` stream; the model's own extras are commands: itemDetail answers with a `detail` message
    // (now when cached, else when the core's fetch finishes), refresh reloads the catalog.
    PropMirror library{"library", m_core->library(), {}, {}, {"itemDetail", "refresh", "markFinished"}, {}};
    // Continue between listening and reading: the setting, the "which format moved last" question, and the Undo bookkeeping.
    PropMirror cross{"cross", m_core->cross(), {"enabled"}, {}, {"resolve", "decline", "convertAnswer"}, {"enabled"}};
    // Sync now (docs/sync.md): one user-triggered pass in the core; the phone UI shows its state and starts it.
    PropMirror syncNow{"sync", m_core->syncNow(), {"state", "busy", "lastSyncedMs", "error", "pendingCount", "heldQueues"}, {}, {"syncNow"}, {}};
    m_objs = {player, session, downloads, catalog, library, cross, syncNow};
    // Casting (docs/cast-design.md 5.6): additive, only when the core was built with it. No command takes a URL: the UI cannot ask
    // the core to cast anything but the book that is loaded.
    if (m_core->cast())
        m_objs.append(PropMirror{"cast", m_core->cast(),
            {"available", "discoveryAvailable", "discovering", "state", "deviceName", "deviceId", "error"}, {},
            {"startDiscovery", "stopDiscovery", "connectDevice", "connectHost", "stopCasting", "clearError"}, {}});
    for (const PropMirror &o : std::as_const(m_objs)) watch(o.obj, o.props);

    m_models = {{"chapters", pl->chapters(), false, true, {}},
                {"bookmarks", pl->bookmarks(), false, true, {}},
                {"libraries", m_core->session()->libraries(), false, true, {}},
                {"downloads", m_core->downloads()->model(), true, true, {}}};
    if (m_core->cast()) m_models.append(ModelMirror{"castDevices", m_core->cast()->devices(), false, true, {}});
    for (ModelMirror &m : m_models) {
        if (!m.model) continue;
        auto mark = [this, &m] { m.dirty = true; scheduleFlush(); };
        // the lambda captures a reference into the vector: it is never resized after this point
        connect(m.model, &QAbstractItemModel::modelReset, this, mark);
        connect(m.model, &QAbstractItemModel::rowsInserted, this, mark);
        connect(m.model, &QAbstractItemModel::rowsRemoved, this, mark);
        connect(m.model, &QAbstractItemModel::rowsMoved, this, mark);
        connect(m.model, &QAbstractItemModel::layoutChanged, this, mark);
        connect(m.model, &QAbstractItemModel::dataChanged, this, mark);
    }

    LibraryModel *lib = m_core->library();
    auto markBooks = [this] { m_booksDirty = true; scheduleFlush(); };
    connect(lib, &QAbstractItemModel::modelReset, this, markBooks);
    connect(lib, &QAbstractItemModel::rowsInserted, this, markBooks);
    connect(lib, &QAbstractItemModel::rowsRemoved, this, markBooks);
    connect(lib, &QAbstractItemModel::dataChanged, this, markBooks);
    connect(lib, &QAbstractItemModel::layoutChanged, this, markBooks);
    connect(lib, &LibraryModel::countChanged, this, markBooks);

    auto detailMsg = [this](const QString &id, bool ok) {
        QJsonObject m{{"t", "detail"}, {"id", id}, {"ok", ok}};
        if (ok) m["d"] = QJsonObject::fromVariantMap(m_core->library()->cachedItemDetail(id));
        return m;
    };
    connect(lib, &LibraryModel::itemDetailReady, this, [this, detailMsg](const QString &id) { broadcast(detailMsg(id, true)); });
    connect(lib, &LibraryModel::itemDetailFailed, this, [this, detailMsg](const QString &id) { broadcast(detailMsg(id, false)); });

    connect(pl, &PlayerController::seeked, this, [this](double s) { broadcast({{"t", "event"}, {"o", "player"}, {"n", "seeked"}, {"a", QJsonArray{s}}}); });
    connect(m_core->cross(), &CrossFormatService::resolved, this, [this](const QString &tag, const QVariantMap &r) {
        broadcast({{"t", "event"}, {"o", "cross"}, {"n", "resolved"}, {"a", QJsonArray{tag, QJsonObject::fromVariantMap(r)}}});
    });
    // Core-side conversion for the media buttons (OrielCore::playWithContinuity): the UI process owns the word map and the reader, so
    // ask the connected UIs; the first answer wins (CrossFormatService ignores the rest). Nobody connected: refuse at once.
    m_core->cross()->setConverter([this](const QString &tag, const QString &bookId, const QString &cfi) {
        if (clientCount() == 0) return false;
        broadcast({{"t", "event"}, {"o", "cross"}, {"n", "convertRequest"}, {"a", QJsonArray{tag, bookId, cfi}}});
        return true;
    });
    // The gateway's ebook sync profile and the login an invite or a Refetch delivered: the reader lives in the UI process (local socket only).
    connect(m_core->session()->gateway(), &GatewayManager::profileReceived, this, [this](const QString &u, const QString &user, const QString &lan, bool personal) {
        broadcast({{"t", "event"}, {"o", "session"}, {"n", "profile"}, {"a", QJsonArray{u, user, lan, personal}}});
    });
    connect(m_core->session()->gateway(), &GatewayManager::bookbridgeReceived, this, [this](const QString &u, const QString &user, const QString &lan, const QString &key) {
        broadcast({{"t", "event"}, {"o", "session"}, {"n", "bookbridge"}, {"a", QJsonArray{u, user, lan, key}}});
    });
    connect(pl, &PlayerController::bookFinished, this, [this] { broadcast({{"t", "event"}, {"o", "player"}, {"n", "bookFinished"}, {"a", QJsonArray{}}}); });
    connect(m_core->client(), &AbsClient::tokenRefreshed, this, [this] { noteTokenChanged(); });
    connect(m_core->session(), &Session::changed, this, [this] { noteTokenChanged(); });
    connect(&RequestGate::instance(), &RequestGate::accessChanged, this, [this] { noteTokenChanged(); });
}

// The Cloudflare Access service token and the host it is for: the UI process loads covers itself and needs both (local socket only).
QString CoreServer::accessKey() const
{
    const RequestGate &g = RequestGate::instance();
    return g.access().joined() + QLatin1Char('\n') + m_core->session()->serverUrl() + QLatin1Char('\n') + g.gatewayHost() + QLatin1Char('\n') + g.gatewaySession();
}

void CoreServer::noteTokenChanged()
{
    const QByteArray h = QCryptographicHash::hash(m_core->authToken().toUtf8() + accessKey().toUtf8(), QCryptographicHash::Sha256);
    if (h == m_lastTokenHash) return;
    m_lastTokenHash = h;
    broadcast({{"t", "tokenChanged"}});     // the value itself is only ever sent in answer to getToken
}

void CoreServer::onNewConnection()
{
    while (QLocalSocket *s = m_server.nextPendingConnection()) {
        if (!peerIsCurrentUser(s)) {   // another account's process: no answer, nothing
            qWarning("oriel core: refused a connection from another user");
            s->abort();
            s->deleteLater();
            continue;
        }
        auto *p = new Peer;
        p->sock = s;
        m_peers.append(p);
        connect(s, &QLocalSocket::readyRead, this, [this, p] { onReadyRead(p); });
        connect(s, &QLocalSocket::disconnected, this, [this, p] { drop(p); });
    }
}

void CoreServer::drop(Peer *p)
{
    if (!m_peers.removeOne(p)) return;
    const bool hadHello = p->hello;
    p->sock->deleteLater();
    delete p;
    if (hadHello) emit clientDisconnected();
    const bool vis = anyClientVisible();
    if (vis != m_wasVisible) { m_wasVisible = vis; emit visibilityChanged(vis); }
}

void CoreServer::onReadyRead(Peer *p)
{
    p->dec.feed(p->sock->readAll());
    QJsonObject m;
    while (p->dec.next(m)) {
        onMessage(p, m);
        if (!m_peers.contains(p)) return;
    }
    if (p->dec.bad()) { p->sock->abort(); }
}

void CoreServer::send(Peer *p, const QJsonObject &m)
{
    if (p->sock->state() == QLocalSocket::ConnectedState) p->sock->write(encodeFrame(m));
}

void CoreServer::broadcast(const QJsonObject &m)
{
    const QVector<Peer *> peers = m_peers;
    for (Peer *p : peers)
        if (m_peers.contains(p) && p->hello) send(p, m);
}

void CoreServer::onMessage(Peer *p, const QJsonObject &m)
{
    const QString t = m["t"].toString();
    if (t == QLatin1String("hello")) { onHello(p, m); return; }
    if (!p->hello) { p->sock->abort(); return; }          // anything before hello is a protocol error
    if (t == QLatin1String("visible")) {
        p->visible = m["v"].toBool();
        p->lastHot = -kHotIntervalMs;                      // the first push after becoming visible is immediate
        const bool vis = anyClientVisible();
        if (vis != m_wasVisible) { m_wasVisible = vis; emit visibilityChanged(vis); }
        scheduleFlush();
    } else if (t == QLatin1String("call") || t == QLatin1String("set")) {
        onCall(p, m);
    } else if (t == QLatin1String("getToken")) {
        send(p, {{"t", "token"}, {"id", m["id"]}, {"token", m_core->authToken()}, {"access", RequestGate::instance().access().joined()},
                 {"server", m_core->session()->serverUrl()}, {"gwHost", RequestGate::instance().gatewayHost()},
                 {"gwSession", RequestGate::instance().gatewaySession()}, {"gwExpires", double(RequestGate::instance().gatewayExpiresAt())}});
    } else if (t == QLatin1String("unauthorized")) {
        emit unauthorizedReported();
        // The core owns the refresh token: a request now either refreshes (tokenRefreshed -> tokenChanged) or drops the session.
        if (m_core->isWriter() && m_core->client()->hasToken()) m_core->client()->fetchMe();
    } else if (t == QLatin1String("ping")) {
        send(p, {{"t", "pong"}});
    }
}

void CoreServer::onHello(Peer *p, const QJsonObject &m)
{
    const int cp = m["proto"].toInt(), cmin = m["minProto"].toInt(cp);
    if (cp < kMinProtocol || cmin > kProtocol) {
        send(p, {{"t", "reject"}, {"reason", "version"}, {"proto", kProtocol}, {"minProto", kMinProtocol}});
        emit versionRejected(cp, cmin);
        p->sock->disconnectFromServer();                     // after the reject is flushed
        return;
    }
    p->proto = qMin(cp, kProtocol);
    p->hello = true;
    p->visible = m["visible"].toBool();
    send(p, {{"t", "welcome"}, {"proto", p->proto}, {"epoch", QString::number(m_epoch)}, {"writer", m_core->isWriter()}});
    emit clientConnected();
    const bool vis = anyClientVisible();
    if (vis != m_wasVisible) { m_wasVisible = vis; emit visibilityChanged(vis); }
    scheduleFlush();
}

namespace {
bool invokeByName(QObject *o, const QString &name, const QJsonArray &args, QString *err)
{
    const QMetaObject *mo = o->metaObject();
    const QByteArray n = name.toLatin1();
    for (int i = 0; i < mo->methodCount(); ++i) {
        const QMetaMethod mm = mo->method(i);
        if (mm.methodType() == QMetaMethod::Signal || mm.name() != n || mm.parameterCount() != int(args.size()) || args.size() > 4) continue;
        QVariant v[4];
        QGenericArgument a[4];
        bool ok = true;
        for (int k = 0; k < int(args.size()); ++k) {
            v[k] = args[k].toVariant();
            const QMetaType pt = mm.parameterMetaType(k);
            if (!v[k].convert(pt)) { ok = false; break; }
            a[k] = QGenericArgument(pt.name(), v[k].constData());
        }
        if (!ok) continue;
        if (mm.invoke(o, Qt::DirectConnection, a[0], a[1], a[2], a[3])) return true;
    }
    if (err) *err = QStringLiteral("no such method");
    return false;
}
}

void CoreServer::onCall(Peer *p, const QJsonObject &m)
{
    const bool isSet = m["t"].toString() == QLatin1String("set");
    const QString on = m["o"].toString(), name = isSet ? m["p"].toString() : m["m"].toString();
    QString err;
    bool ok = false;
    const PropMirror *mir = nullptr;
    for (const PropMirror &o : std::as_const(m_objs))
        if (o.name == on) mir = &o;
    if (!mir) {
        err = QStringLiteral("unknown object");
    } else if (isSet) {
        if (!mir->writable.contains(name)) err = QStringLiteral("not writable");
        else ok = mir->obj->setProperty(name.toLatin1(), m["v"].toVariant());
    } else {
        if (!mir->commands.contains(name)) err = QStringLiteral("command not allowed");
        else ok = invokeByName(mir->obj, name, m["a"].toArray(), &err);
    }
    if (!ok) ++m_rejected;
    // The writer's UI may have shown the value at once (optimistic): send it the core's real value even if the core kept the old one.
    if (isSet && mir && mir->writable.contains(name)) { p->props.remove(on + QLatin1Char('.') + name); scheduleFlush(); }
    // The UI showed "syncing" at once (optimistic); a pass that ends before the next flush (signed out) must still answer it.
    if (ok && !isSet && on == QLatin1String("sync")) {
        for (const char *k : {"state", "busy", "lastSyncedMs", "error", "pendingCount", "heldQueues"}) p->props.remove(QLatin1String("sync.") + QLatin1String(k));
        scheduleFlush();
    }
    if (ok && !isSet && on == QLatin1String("library") && name == QLatin1String("itemDetail")) {
        const QString id = m["a"].toArray().at(0).toString();
        const QVariantMap d = m_core->library()->cachedItemDetail(id);
        if (!d.isEmpty()) send(p, {{"t", "detail"}, {"id", id}, {"ok", true}, {"d", QJsonObject::fromVariantMap(d)}});
    }
    if (ok && !isSet && on == QLatin1String("player") && name == QLatin1String("loadBook")) playWhenLoaded(m["a"].toArray().at(0).toString());
    if (m.contains("id")) send(p, {{"t", "result"}, {"id", m["id"]}, {"ok", ok}, {"error", ok ? QString() : err}});
}

// A UI "listen to this book" is an explicit user action: play as soon as the book has loaded, even when the core itself is
// configured to park books after a load (the Android service core never autoplays on its own; abp::android::loadBook does the
// same for the service's own callers). One shot; a failed load never fires it.
void CoreServer::playWhenLoaded(const QString &bookId)
{
    PlayerController *pl = m_core->player();
    if (bookId.isEmpty() || !pl) return;
    auto *ctx = new QObject(pl);
    connect(pl, &PlayerController::hasBookChanged, ctx, [pl, ctx, bookId] {
        if (!pl->hasBook() || pl->bookId() != bookId) return;
        ctx->deleteLater();
        // hasBookChanged is emitted while onSessionStarted is still running, before it hands the first file to the output.
        // Playing from inside the signal sent "play" to an output that had no source yet (the Android bridge answered
        // "nothing to play" and paused the core while the player then started anyway: audio running, UI paused, no
        // progress synced). Let the load finish first.
        QTimer::singleShot(0, pl, [pl, bookId] { if (pl->hasBook() && pl->bookId() == bookId) pl->play(); });
    });
    connect(pl, &PlayerController::errorChanged, ctx, [pl, ctx] { if (!pl->error().isEmpty()) ctx->deleteLater(); });
    QTimer::singleShot(60000, ctx, [ctx] { ctx->deleteLater(); });
}

void CoreServer::scheduleFlush()
{
    if (m_flushQueued) return;
    m_flushQueued = true;
    QTimer::singleShot(0, this, [this] { m_flushQueued = false; flush(); });
}

QJsonValue CoreServer::readProp(QObject *o, const QString &prop) const { return toJson(o->property(prop.toLatin1())); }

CoreServer::Rows CoreServer::readRows(const ModelMirror &m) const
{
    Rows r;
    if (!m.model) return r;
    const QHash<int, QByteArray> names = m.model->roleNames();
    QList<int> ids = names.keys();
    std::sort(ids.begin(), ids.end());
    for (int id : ids) r.roles.append(QString::fromLatin1(names[id]));
    const int n = m.model->rowCount();
    for (int row = 0; row < n; ++row) {
        QJsonArray a;
        const QModelIndex ix = m.model->index(row, 0);
        for (int id : ids) a.append(toJson(m.model->data(ix, id)));
        r.rows.append(a);
    }
    return r;
}

void CoreServer::flush()
{
    const qint64 now = m_clock.elapsed();
    for (ModelMirror &m : m_models)
        if (m.dirty) { m.cache = readRows(m); m.dirty = false; }
    if (m_booksDirty) {
        m_books.clear();
        for (const BookSummary &b : m_core->library()->allBooks()) m_books.append(bookToJson(b));
        m_booksDirty = false;
    }
    bool hotPending = false;
    const QVector<Peer *> peers = m_peers;
    for (Peer *p : peers)
        if (m_peers.contains(p) && p->hello) flushPeer(p, now, hotPending);
    if (hotPending && !m_hotTimer.isActive()) m_hotTimer.start(kHotIntervalMs / 2);
}

void CoreServer::flushPeer(Peer *p, qint64 now, bool &hotPending)
{
    const bool hotAllowed = p->visible && now - p->lastHot >= kHotIntervalMs;
    bool hotSent = false;

    for (const PropMirror &o : std::as_const(m_objs)) {
        QJsonObject changed;
        for (const QString &prop : o.props) {
            const bool hot = o.hot.contains(prop);
            if (hot && !p->visible) continue;
            const QString key = o.name + QLatin1Char('.') + prop;
            const QJsonValue v = readProp(o.obj, prop);
            if (p->props.contains(key) && p->props[key] == v) continue;
            if (hot && !hotAllowed) { hotPending = true; continue; }
            changed.insert(prop, v);
            p->props[key] = v;
            if (hot) hotSent = true;
        }
        if (changed.isEmpty()) continue;
        if (changed.contains("positionSec")) ++m_positionFrames;
        send(p, {{"t", "props"}, {"o", o.name}, {"p", changed}});
    }

    for (const ModelMirror &m : std::as_const(m_models)) {
        if (m.hot && !p->visible) continue;
        const Rows &cur = m.cache;
        const bool known = p->rows.contains(m.name);
        const Rows &old = p->rows[m.name];
        if (known && old.roles == cur.roles && old.rows == cur.rows) continue;
        if (m.hot && !hotAllowed) { hotPending = true; continue; }
        if (known && old.roles == cur.roles && old.rows.size() == cur.rows.size()) {
            QJsonArray at;
            for (int i = 0; i < cur.rows.size(); ++i)
                if (old.rows[i] != cur.rows[i]) at.append(QJsonObject{{"r", i}, {"v", cur.rows[i]}});
            send(p, {{"t", "rows"}, {"m", m.name}, {"op", "update"}, {"at", at}});
        } else {
            QJsonArray roles, rows;
            for (const QString &r : cur.roles) roles.append(r);
            for (const QJsonArray &r : cur.rows) rows.append(r);
            send(p, {{"t", "rows"}, {"m", m.name}, {"op", "reset"}, {"roles", roles}, {"rows", rows}});
        }
        p->rows[m.name] = cur;
        if (m.hot) hotSent = true;
    }

    sendBooks(p);
    if (hotSent) p->lastHot = now;
    if (!p->synced) { p->synced = true; send(p, {{"t", "synced"}}); }
}

void CoreServer::sendBooks(Peer *p)
{
    if (p->booksSent && p->books == m_books) return;
    bool onlyProgress = p->booksSent && p->books.size() == m_books.size();
    QJsonArray items;
    if (onlyProgress) {
        for (int i = 0; i < m_books.size() && onlyProgress; ++i) {
            if (p->books[i] == m_books[i]) continue;
            QJsonObject a = p->books[i], b = m_books[i];
            for (const char *k : {"prog", "fin", "eprog", "upd"}) { a.remove(QLatin1String(k)); b.remove(QLatin1String(k)); }
            if (a != b) { onlyProgress = false; break; }
            items.append(QJsonObject{{"id", m_books[i]["id"]}, {"prog", m_books[i]["prog"]}, {"fin", m_books[i]["fin"]}, {"eprog", m_books[i]["eprog"]}, {"upd", m_books[i]["upd"]}});
        }
    }
    if (onlyProgress) {
        send(p, {{"t", "books"}, {"op", "progress"}, {"items", items}});
    } else {
        QJsonArray all;
        for (const QJsonObject &b : std::as_const(m_books)) all.append(b);
        send(p, {{"t", "books"}, {"op", "reset"}, {"books", all}});
    }
    p->books = m_books;
    p->booksSent = true;
}

} // namespace abp::remote
