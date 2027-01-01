// SPDX-License-Identifier: MIT
#include "core_client.h"
#include "api/request_gate.h"
#include "api/catalog_search.h"
#include "downloads/download_source.h"
#include "eq/eqprofile.h"
#include <QJsonDocument>

namespace abp::remote {

// ---- RowsModel ---------------------------------------------------------------------------------------------------

QHash<int, QByteArray> RowsModel::roleNames() const
{
    QHash<int, QByteArray> r;
    for (int i = 0; i < m_roles.size(); ++i) r.insert(Qt::UserRole + 1 + i, m_roles[i].toLatin1());
    return r;
}

QVariant RowsModel::cell(int row, int ri) const
{
    if (row < 0 || row >= m_rows.size() || ri < 0 || ri >= m_roles.size()) return {};
    const QJsonValue v = m_rows[row].at(ri);
    if (m_roles[ri].endsWith(QLatin1String("overUrl"))) return withToken(QUrl(v.toString(), QUrl::TolerantMode), m_owner->authToken());
    return v.toVariant();
}

QVariant RowsModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid()) return {};
    return cell(index.row(), role - Qt::UserRole - 1);
}

QVariantMap RowsModel::get(int row) const
{
    QVariantMap m;
    if (row < 0 || row >= m_rows.size()) return m;
    for (int i = 0; i < m_roles.size(); ++i) m.insert(m_roles[i], cell(row, i));
    return m;
}

int RowsModel::indexAt(double sec) const
{
    const int s = m_roles.indexOf(QStringLiteral("startSec"));
    if (s < 0 || m_rows.isEmpty()) return -1;
    int idx = 0;
    for (int i = 0; i < m_rows.size(); ++i)
        if (m_rows[i].at(s).toDouble() <= sec) idx = i;
    return idx;
}

void RowsModel::reset(const QStringList &roles, const QJsonArray &rows)
{
    const int before = m_rows.size();
    beginResetModel();
    m_roles = roles;
    m_rows.clear();
    for (const QJsonValue &r : rows) m_rows.append(r.toArray());
    endResetModel();
    if (before != m_rows.size()) emit countChanged();
}

void RowsModel::update(const QJsonArray &changes)
{
    for (const QJsonValue &c : changes) {
        const QJsonObject o = c.toObject();
        const int r = o["r"].toInt(-1);
        if (r < 0 || r >= m_rows.size()) continue;
        m_rows[r] = o["v"].toArray();
        emit dataChanged(index(r), index(r));
    }
}

void RowsModel::refreshUrls()
{
    if (!m_rows.isEmpty()) emit dataChanged(index(0), index(m_rows.size() - 1));
}

// ---- ProxyBase ---------------------------------------------------------------------------------------------------

void ProxyBase::apply(const QJsonObject &props)
{
    QSet<QString> ch;
    for (auto it = props.begin(); it != props.end(); ++it) {
        const QVariant v = it.value().toVariant();
        if (m_p.contains(it.key()) && m_p[it.key()] == v) continue;
        m_p[it.key()] = v;
        ch.insert(it.key());
    }
    if (!ch.isEmpty()) propsChanged(ch);
}

void ProxyBase::resetState()
{
    QSet<QString> ch;
    for (auto it = m_p.begin(); it != m_p.end(); ++it) ch.insert(it.key());
    m_p.clear();
    if (!ch.isEmpty()) propsChanged(ch);
}

bool ProxyBase::call(const QString &method, const QJsonArray &args) { return m_client->sendCall(m_name, method, args); }
bool ProxyBase::setRemote(const QString &prop, const QJsonValue &v) { return m_client->sendSet(m_name, prop, v); }

// ---- RemotePlayer ------------------------------------------------------------------------------------------------

RemotePlayer::RemotePlayer(CoreClient *c, QObject *parent) : ProxyBase(c, QStringLiteral("player"), parent) {}
QAbstractItemModel *RemotePlayer::chapters() const { return m_client->model(QStringLiteral("chapters")); }
QVariantList RemotePlayer::eqPresets() const { return abp::eq::presetsForUi(); }   // the presets are built in: no round trip
QAbstractItemModel *RemotePlayer::bookmarks() const { return m_client->model(QStringLiteral("bookmarks")); }
QUrl RemotePlayer::coverUrl() const { return withToken(QUrl(str("coverUrl"), QUrl::TolerantMode), m_client->authToken()); }

void RemotePlayer::setVolume(double v)
{
    v = qBound(0.0, v, 1.0);
    if (m_p.contains("volume") && qFuzzyCompare(1 + num("volume"), 1 + v)) return;
    m_p["volume"] = v;                      // optimistic, so a slider does not stutter; the core's echo confirms it
    emit volumeChanged();
    setRemote("volume", v);
}
void RemotePlayer::setMuted(bool m)
{
    if (muted() == m) return;
    m_p["muted"] = m;
    emit mutedChanged();
    setRemote("muted", m);
}
void RemotePlayer::setDefaultSleepMinutes(int m)
{
    if (defaultSleepMinutes() == m) return;
    m_p["defaultSleepMinutes"] = m;
    emit defaultSleepMinutesChanged();
    setRemote("defaultSleepMinutes", m);
}

// Settings the UI writes: shown at once (so a switch does not bounce), sent to the core, and re-sent after a reconnect.
#define ABP_REMOTE_SET(Class, name, Name, Type, sig) \
    void Class::set##Name(Type v) { if (m_p.contains(#name) && m_p[#name] == QVariant(v)) return; m_p[#name] = v; emit sig(); setRemote(#name, v); }
ABP_REMOTE_SET(RemotePlayer, headsetMode, HeadsetMode, const QString &, headsetModeChanged)
ABP_REMOTE_SET(RemotePlayer, skipBackSec, SkipBackSec, int, skipSecondsChanged)
ABP_REMOTE_SET(RemotePlayer, skipForwardSec, SkipForwardSec, int, skipSecondsChanged)
ABP_REMOTE_SET(RemotePlayer, pauseOnUnplug, PauseOnUnplug, bool, pauseOnUnplugChanged)
ABP_REMOTE_SET(RemotePlayer, defaultRate, DefaultRate, double, defaultRateChanged)
ABP_REMOTE_SET(RemotePlayer, eqPreset, EqPreset, const QString &, eqPresetChanged)
ABP_REMOTE_SET(RemoteDownloads, wifiOnly, WifiOnly, bool, wifiOnlyChanged)
#undef ABP_REMOTE_SET

void RemotePlayer::propsChanged(const QSet<QString> &s)
{
    if (any(s, {"hasBook"})) emit hasBookChanged();
    if (any(s, {"title", "author", "narrator", "coverUrl"})) emit metadataChanged();
    if (any(s, {"chapterTitle", "chapterIndex", "chapterStartSec", "chapterEndSec"})) emit chapterChanged();
    if (any(s, {"chapterCount"})) emit chaptersChanged();
    if (any(s, {"positionSec"})) emit positionChanged();
    if (any(s, {"durationSec"})) emit durationChanged();
    if (any(s, {"rate"})) emit rateChanged();
    if (any(s, {"volume"})) emit volumeChanged();
    if (any(s, {"muted"})) emit mutedChanged();
    if (any(s, {"playing"})) emit playingChanged();
    if (any(s, {"buffering"})) emit bufferingChanged();
    if (any(s, {"sleepRemainingSec"})) emit sleepChanged();
    if (any(s, {"error"})) emit errorChanged();
    if (any(s, {"notice"})) emit noticeChanged();
    if (any(s, {"loading"})) emit loadingChanged();
    if (any(s, {"bookId"})) emit bookIdChanged();
    if (any(s, {"serverPositionSec", "serverDevice"})) emit serverPositionChanged();
    if (any(s, {"defaultSleepMinutes"})) emit defaultSleepMinutesChanged();
    if (any(s, {"headsetMode"})) emit headsetModeChanged();
    if (any(s, {"skipBackSec", "skipForwardSec"})) emit skipSecondsChanged();
    if (any(s, {"pauseOnUnplug"})) emit pauseOnUnplugChanged();
    if (any(s, {"defaultRate"})) emit defaultRateChanged();
    if (any(s, {"eqPreset", "eqSupported"})) emit eqPresetChanged();
}

// ---- RemoteSession -----------------------------------------------------------------------------------------------

RemoteSession::RemoteSession(CoreClient *c, QObject *parent) : ProxyBase(c, QStringLiteral("session"), parent)
{
    connect(c, &CoreClient::connectedChanged, this, &RemoteSession::changed);
}
// The core's own answer (Session::ready: restore() has decided), once its state is here. A core that does not send it counts as
// decided as soon as the state arrived.
bool RemoteSession::ready() const { return m_client->isConnected() && (!m_p.contains(QStringLiteral("ready")) || flag("ready")); }
QAbstractItemModel *RemoteSession::libraries() const { return m_client->model(QStringLiteral("libraries")); }
void RemoteSession::propsChanged(const QSet<QString> &s)
{
    if (any(s, {"serverUrl", "username", "loggedIn", "error", "busy", "ready"})) emit changed();
    if (any(s, {"remoteAccessConfigured", "remoteAccessHint", "remoteAccessBlocked", "remoteAccessError"})) emit accessChanged();
    if (any(s, {"gatewayJson"})) emit gatewayChanged();
    if (any(s, {"probeJson"})) emit probeChanged();
    if (any(s, {"currentLibraryId"})) emit currentLibraryChanged();
}

// ---- RemoteDownloads ---------------------------------------------------------------------------------------------

RemoteDownloads::RemoteDownloads(CoreClient *c, QObject *parent) : ProxyBase(c, QStringLiteral("downloads"), parent) {}
QAbstractItemModel *RemoteDownloads::model() const { return m_client->model(QStringLiteral("downloads")); }
QString RemoteDownloads::ebookKey(const QString &itemId) const { return abp::ebookKey(itemId); }
void RemoteDownloads::setCacheLimitMB(int mb)
{
    if (cacheLimitMB() == mb) return;
    m_p["cacheLimitMB"] = mb;
    emit cacheChanged();
    setRemote("cacheLimitMB", mb);
}
QString RemoteDownloads::stateOf(const QString &bookId) const
{
    const RowsModel *m = m_client->model(QStringLiteral("downloads"));
    const int b = m->indexOfRole(QStringLiteral("bookId")), s = m->indexOfRole(QStringLiteral("status"));
    if (b < 0 || s < 0) return {};
    for (int i = 0; i < m->rowCount(); ++i)
        if (m->data(m->index(i), Qt::UserRole + 1 + b).toString() == bookId) return m->data(m->index(i), Qt::UserRole + 1 + s).toString();
    return {};
}
void RemoteDownloads::propsChanged(const QSet<QString> &s)
{
    if (any(s, {"count", "totalBytes", "activeCount", "revision"})) emit revisionChanged();
    if (any(s, {"cacheBytes", "cacheLimitMB"})) emit cacheChanged();
    if (any(s, {"freeBytes", "deviceBytes"})) emit storageChanged();
    if (any(s, {"wifiOnly"})) emit wifiOnlyChanged();
    if (any(s, {"waitingForWifi"})) emit waitingForWifiChanged();
}

// ---- RemoteCross --------------------------------------------------------------------------------------------------

RemoteCross::RemoteCross(CoreClient *c, QObject *parent) : ProxyBase(c, QStringLiteral("cross"), parent) {}
void RemoteCross::propsChanged(const QSet<QString> &s) { if (any(s, {"enabled"})) emit enabledChanged(); }
void RemoteCross::setEnabled(bool on)
{
    if (enabled() == on && m_p.contains("enabled")) return;
    m_p["enabled"] = on;                    // optimistic; the core's echo confirms it
    emit enabledChanged();
    setRemote("enabled", on);
}

// ---- RemoteSync ---------------------------------------------------------------------------------------------------

RemoteSync::RemoteSync(CoreClient *c, QObject *parent) : ProxyBase(c, QStringLiteral("sync"), parent)
{
    // A core that does not know the object (older build behind a --remote UI) refuses the command: show it as the error.
    connect(c, &CoreClient::commandFailed, this, [this](const QString &obj, const QString &, const QString &err) {
        if (obj != QLatin1String("sync")) return;
        m_p["state"] = QStringLiteral("error");
        m_p["error"] = err;
        emit changed();
    });
}
void RemoteSync::propsChanged(const QSet<QString> &) { emit changed(); }
void RemoteSync::syncNow()
{
    if (busy()) return;
    if (!m_client->isConnected()) {
        // No core to ask: fail the way a failed pass does (the UI offers Retry).
        m_p["state"] = QStringLiteral("error");
        m_p["error"] = tr("The Oriel service is not running.");
        emit changed();
        return;
    }
    m_p["state"] = QStringLiteral("syncing");     // optimistic; the core's echo replaces it
    m_p["error"] = QString();
    emit changed();
    call("syncNow");
}

// ---- RemoteCast ---------------------------------------------------------------------------------------------------

RemoteCast::RemoteCast(CoreClient *c, QObject *parent) : ProxyBase(c, QStringLiteral("cast"), parent)
{
    // A core that has no casting refuses the commands: show it as an error rather than nothing.
    connect(c, &CoreClient::commandFailed, this, [this](const QString &obj, const QString &, const QString &) {
        if (obj != QLatin1String("cast")) return;
        m_p["error"] = tr("Casting is not available in this version of the Oriel service.");
        emit changed();
    });
}
QAbstractItemModel *RemoteCast::devices() const { return m_client->model(QStringLiteral("castDevices")); }

// ---- RemoteCatalog -----------------------------------------------------------------------------------------------

RemoteCatalog::RemoteCatalog(CoreClient *c, QObject *parent) : ProxyBase(c, QStringLiteral("catalog"), parent) {}
void RemoteCatalog::propsChanged(const QSet<QString> &s)
{
    if (any(s, {"currentLibraryId", "currentLibraryName", "currentIndex"})) emit currentChanged();
    if (any(s, {"loading"})) emit loadingChanged();
    if (any(s, {"error"})) emit errorChanged();
    if (any(s, {"fromCache"})) emit fromCacheChanged();
    if (any(s, {"preferredLibraryId"})) emit preferredChanged();
}
QVariantList RemoteCatalog::search(const QString &query, int limit) const
{
    static const char *const names[] = {"title", "author", "series", "narrator", "mixed"};
    QVariantList out;
    const QVector<BookSummary> &all = m_client->library()->allBooks();
    for (const SearchHit &h : searchBooks(all, query, limit)) {
        const BookSummary &b = all.at(h.index);
        out.push_back(QVariantMap{{"bookId", b.bookId}, {"title", b.title}, {"author", b.author}, {"series", b.series},
                                  {"narrator", b.narrator}, {"score", h.score}, {"field", QString::fromLatin1(names[h.field])}});
    }
    return out;
}

// ---- CoreClient --------------------------------------------------------------------------------------------------

CoreClient::CoreClient(const Options &opts, QObject *parent) : QObject(parent), m_opts(opts), m_delay(opts.retryMs), m_visible(opts.visible)
{
    if (m_opts.socketName.isEmpty()) m_opts.socketName = defaultSocketName();
    m_player = new RemotePlayer(this, this);
    m_session = new RemoteSession(this, this);
    m_library = new LibraryModel(this);
    m_downloads = new RemoteDownloads(this, this);
    m_catalog = new RemoteCatalog(this, this);
    m_cross = new RemoteCross(this, this);
    m_sync = new RemoteSync(this, this);
    m_cast = new RemoteCast(this, this);
    for (const char *n : {"chapters", "bookmarks", "libraries", "downloads", "castDevices"})
        m_models.insert(QString::fromLatin1(n), new RowsModel(this, this));
    connect(m_models["chapters"], &RowsModel::countChanged, m_player, &RemotePlayer::chaptersChanged);
    // The replicated `library` has the same extras as the in-process one: its requests become commands to the core.
    // "Mark as finished": the core owns the queue; this UI's model already shows the change.
    connect(m_library, &LibraryModel::finishedRequested, this, [this](const QString &id, bool finished, const QVariantMap &) {
        sendCall(QStringLiteral("library"), QStringLiteral("markFinished"), {id, finished});
    });
    connect(m_library, &LibraryModel::itemDetailRequested, this, [this](const QString &id) {
        if (!sendCall(QStringLiteral("library"), QStringLiteral("itemDetail"), {id})) m_library->failPendingDetails();
    });
    connect(m_library, &LibraryModel::refreshRequested, this, [this] { sendCall(QStringLiteral("library"), QStringLiteral("refresh"), {}); });
    m_retry.setSingleShot(true);
    connect(&m_retry, &QTimer::timeout, this, &CoreClient::connectNow);
    // Watchdog: a core process that is frozen (Samsung's freezer) or whose event loop is blocked still accepts the connection
    // in the kernel but never answers. Ping while connected; if nothing at all arrives for watchdogMs, drop and reconnect
    // rather than show a UI that waits forever.
    if (m_opts.pingMs > 0) {
        m_watch.setInterval(m_opts.pingMs);
        connect(&m_watch, &QTimer::timeout, this, [this] {
            if (m_sock.state() != QLocalSocket::ConnectedState) return;
            // This process may be the frozen one (backgrounded UI, Doze, the OEM freezer): its timers stop and so does reading the
            // socket, so on thaw the silence is ours. Blame the core only for silence we were awake to hear.
            const qint64 gap = m_lastTick.isValid() ? m_lastTick.restart() : (m_lastTick.start(), 0);
            if (gap > qint64(m_opts.pingMs) * 3 + 1000 || m_sock.bytesAvailable() > 0) {
                m_lastRx.restart();
                sendRaw({{"t", "ping"}});
                return;
            }
            if (m_opts.watchdogMs > 0 && m_lastRx.isValid() && m_lastRx.elapsed() > m_opts.watchdogMs) {
                qWarning("remote: the core has been silent for %lld ms, dropping the connection", qint64(m_lastRx.elapsed()));
                m_sock.abort();
                onDisconnected();
                emit coreUnresponsive();
                return;
            }
            sendRaw({{"t", "ping"}});
        });
    }
    connect(&m_sock, &QLocalSocket::connected, this, &CoreClient::onConnected);
    connect(&m_sock, &QLocalSocket::readyRead, this, &CoreClient::onReadyRead);
    connect(&m_sock, &QLocalSocket::disconnected, this, &CoreClient::onDisconnected);
    connect(&m_sock, &QLocalSocket::errorOccurred, this, [this](QLocalSocket::LocalSocketError e) {
        // A failed connect (no core yet) reports an error and no disconnected(): retry from here. PeerClosed comes with disconnected().
        if (e == QLocalSocket::PeerClosedError) return;
        m_sock.abort();
        onDisconnected();
    });

}

CoreClient::~CoreClient() { stop(); }

ProxyBase *CoreClient::proxy(const QString &name) const
{
    if (name == QLatin1String("player")) return m_player;
    if (name == QLatin1String("session")) return m_session;
    if (name == QLatin1String("downloads")) return m_downloads;
    if (name == QLatin1String("catalog")) return m_catalog;
    if (name == QLatin1String("cross")) return m_cross;
    if (name == QLatin1String("sync")) return m_sync;
    if (name == QLatin1String("cast")) return m_cast;
    return nullptr;
}

void CoreClient::start()
{
    m_running = true;
    m_incompatible = false;
    m_delay = m_opts.retryMs;
    if (m_opts.pingMs > 0) { m_lastTick.invalidate(); m_watch.start(); }
    if (m_sock.state() == QLocalSocket::UnconnectedState) connectNow();
}

void CoreClient::stop()
{
    m_running = false;
    m_retry.stop();
    m_watch.stop();
    if (m_sock.state() != QLocalSocket::UnconnectedState) m_sock.abort();
    if (m_synced) { m_synced = false; emit connectedChanged(); }
    m_welcomed = false;
}

void CoreClient::connectNow()
{
    if (!m_running || m_sock.state() != QLocalSocket::UnconnectedState) return;
    m_dec = FrameDecoder();
    m_sock.connectToServer(m_opts.socketName);
}

void CoreClient::onConnected()
{
    if (!peerIsCurrentUser(&m_sock)) {   // whatever listens there is not ours (R3S-11): send nothing, do not retry
        qWarning("remote: the core socket belongs to another user; not connecting");
        m_incompatible = true;
        m_sock.abort();
        return;
    }
    m_welcomed = false;
    m_lastRx.restart();
    sendRaw({{"t", "hello"}, {"proto", m_opts.protocol}, {"minProto", m_opts.minProtocol}, {"visible", m_visible}, {"app", "oriel-ui"}});
}

void CoreClient::onDisconnected()
{
    if (m_synced || m_welcomed) { m_synced = false; m_welcomed = false; emit connectedChanged(); }
    m_pendingCalls.clear();
    m_library->failPendingDetails();         // a request in flight will never be answered; ask again after reconnecting
    if (m_running && !m_incompatible && !m_retry.isActive()) {
        m_retry.start(m_delay);
        m_delay = qMin(m_delay * 2, m_opts.maxRetryMs);
    }
}

void CoreClient::onReadyRead()
{
    m_lastRx.restart();
    m_dec.feed(m_sock.readAll());
    QJsonObject m;
    while (m_dec.next(m)) onMessage(m);
    if (m_dec.bad()) m_sock.abort();
}

bool CoreClient::sendRaw(const QJsonObject &m)
{
    if (m_sock.state() != QLocalSocket::ConnectedState) return false;
    m_sock.write(encodeFrame(m));
    return true;
}

bool CoreClient::sendCall(const QString &obj, const QString &method, const QJsonArray &args)
{
    if (!m_synced) { qWarning("remote: command %s.%s dropped: not connected to the core", qPrintable(obj), qPrintable(method)); return false; }
    const QString id = QString::number(m_nextId++);
    m_pendingCalls.insert(id, obj + QLatin1Char('.') + method);
    return sendRaw({{"t", "call"}, {"id", id}, {"o", obj}, {"m", method}, {"a", args}});
}

bool CoreClient::sendSet(const QString &obj, const QString &prop, const QJsonValue &v)
{
    if (!m_synced) {
        // A setting is state, not an event: the newest value per property is kept and sent once the core is back.
        m_deferredSets.insert(obj + QLatin1Char('.') + prop, {obj, prop, v});
        return false;
    }
    const QString id = QString::number(m_nextId++);
    m_pendingCalls.insert(id, obj + QLatin1Char('.') + prop);
    return sendRaw({{"t", "set"}, {"id", id}, {"o", obj}, {"p", prop}, {"v", v}});
}

void CoreClient::setVisible(bool v)
{
    if (m_visible == v) return;
    m_visible = v;
    if (m_welcomed) sendRaw({{"t", "visible"}, {"v", v}});
}

void CoreClient::requestToken()
{
    if (m_welcomed) sendRaw({{"t", "getToken"}, {"id", "token"}});
}

void CoreClient::reportUnauthorized()
{
    if (m_welcomed) sendRaw({{"t", "unauthorized"}});
}

void CoreClient::resetAll()
{
    m_player->resetState();
    m_session->resetState();
    m_downloads->resetState();
    m_catalog->resetState();
    m_cross->resetState();
    m_sync->resetState();
    m_cast->resetState();
    for (RowsModel *m : std::as_const(m_models)) m->clear();
    m_books.clear();
    m_library->setBooks({});
    m_library->clearItemDetails();
    m_library->failPendingDetails();
    m_library->setLoading(false);
    m_library->setError({});
    m_token.clear();
}

void CoreClient::rebuildLibrary()
{
    QVector<BookSummary> v = m_books;
    for (BookSummary &b : v) b.coverUrl = withToken(b.coverUrl, m_token);
    m_library->setBooks(v);
}

void CoreClient::applyBooks(const QJsonObject &m)
{
    if (m["op"].toString() == QLatin1String("reset")) {
        m_books.clear();
        for (const QJsonValue &b : m["books"].toArray()) m_books.append(bookFromJson(b.toObject()));
        rebuildLibrary();
        return;
    }
    for (const QJsonValue &iv : m["items"].toArray()) {       // progress only: the view keeps its order
        const QJsonObject o = iv.toObject();
        for (BookSummary &b : m_books) {
            if (b.bookId != o["id"].toString()) continue;
            b.progress = o["prog"].toDouble(); b.isFinished = o["fin"].toBool(); b.ebookProgress = o["eprog"].toDouble();
            b.lastUpdate = qint64(o["upd"].toDouble());
            m_library->updateProgress(b.bookId, b.progress, b.isFinished, b.lastUpdate);
            m_library->updateEbookProgress(b.ebookItemId.isEmpty() ? b.bookId : b.ebookItemId, b.ebookProgress);
            break;
        }
    }
}

void CoreClient::onMessage(const QJsonObject &m)
{
    const QString t = m["t"].toString();
    if (t == QLatin1String("welcome")) {
        m_proto = m["proto"].toInt();
        m_epoch = m["epoch"].toString();
        m_welcomed = true;
        m_delay = m_opts.retryMs;
        if (m_lastEpoch != m_epoch) {
            const bool restarted = !m_lastEpoch.isEmpty();
            resetAll();                                       // a different core: nothing of the old state is true
            m_lastEpoch = m_epoch;
            if (restarted) emit coreRestarted();
        }
    } else if (t == QLatin1String("reject")) {
        m_incompatible = true;
        emit versionMismatch(m["proto"].toInt(), m["minProto"].toInt());
        emit connectedChanged();
        m_sock.abort();
    } else if (t == QLatin1String("props")) {
        const QString o = m["o"].toString();
        const QJsonObject p = m["p"].toObject();
        if (p.contains("positionSec")) emit positionFramesSeen(++m_posFrames);
        if (ProxyBase *px = proxy(o)) px->apply(p);
        if (o == QLatin1String("catalog")) { m_library->setLoading(m_catalog->loading()); m_library->setError(m_catalog->error()); }
    } else if (t == QLatin1String("detail")) {
        if (m["ok"].toBool()) m_library->setItemDetail(m["id"].toString(), m["d"].toObject().toVariantMap());
        else m_library->failPendingDetails();
    } else if (t == QLatin1String("rows")) {
        if (RowsModel *r = m_models.value(m["m"].toString())) {
            if (m["op"].toString() == QLatin1String("reset")) {
                QStringList roles;
                for (const QJsonValue &v : m["roles"].toArray()) roles.append(v.toString());
                r->reset(roles, m["rows"].toArray());
            } else {
                r->update(m["at"].toArray());
            }
        }
    } else if (t == QLatin1String("books")) {
        applyBooks(m);
    } else if (t == QLatin1String("synced")) {
        m_synced = true;
        emit connectedChanged();
        emit synced();
        requestToken();
        const auto deferred = std::exchange(m_deferredSets, {});
        for (const DeferredSet &d : deferred) sendSet(d.obj, d.prop, d.v);
    } else if (t == QLatin1String("token")) {
        // The UI process loads covers itself: it needs the Access service token too (kept in memory only).
        {
            QString err;
            const QString joined = m["access"].toString();
            const CfAccess a = joined.isEmpty() ? CfAccess() : CfAccess::parse(joined, {}, &err);
            RequestGate &g = RequestGate::instance();
            if (a.joined() != g.access().joined()) g.setAccess(a);
            g.setServerOrigin(QUrl(m["server"].toString()));
            // Oriel gateway mode: the session lives in the core; the UI process needs it for covers (kept in memory only).
            g.setGatewayHost(m["gwHost"].toString());
            g.setGatewaySession(m["gwSession"].toString(), qint64(m["gwExpires"].toDouble()));
        }
        const QString tk = m["token"].toString();
        if (tk != m_token) {
            m_token = tk;
            rebuildLibrary();
            for (RowsModel *r : std::as_const(m_models)) r->refreshUrls();
            m_player->tokenChanged();
        }
        emit tokenReceived();
    } else if (t == QLatin1String("tokenChanged")) {
        requestToken();
    } else if (t == QLatin1String("result")) {
        const QString what = m_pendingCalls.take(m["id"].toString());
        if (!m["ok"].toBool()) {
            const int dot = what.indexOf(QLatin1Char('.'));
            emit commandFailed(what.left(dot), what.mid(dot + 1), m["error"].toString());
        }
    } else if (t == QLatin1String("event")) {
        if (m["o"].toString() == QLatin1String("player")) {
            if (m["n"].toString() == QLatin1String("seeked")) emit m_player->seeked(m["a"].toArray().at(0).toDouble());
            else if (m["n"].toString() == QLatin1String("bookFinished")) emit m_player->bookFinished();
        } else if (m["o"].toString() == QLatin1String("session")) {
            const QJsonArray a = m["a"].toArray();
            if (m["n"].toString() == QLatin1String("profile")) emit m_session->profileReceived(a.at(0).toString(), a.at(1).toString(), a.at(2).toString(), a.at(3).toBool());
            else if (m["n"].toString() == QLatin1String("bookbridge")) emit m_session->bookbridgeReceived(a.at(0).toString(), a.at(1).toString(), a.at(2).toString(), a.at(3).toString());
        } else if (m["o"].toString() == QLatin1String("cross") && m["n"].toString() == QLatin1String("resolved")) {
            const QJsonArray a = m["a"].toArray();
            emit m_cross->resolved(a.at(0).toString(), a.at(1).toObject().toVariantMap());
        } else if (m["o"].toString() == QLatin1String("cross") && m["n"].toString() == QLatin1String("convertRequest")) {
            const QJsonArray a = m["a"].toArray();
            emit m_cross->convertRequested(a.at(0).toString(), a.at(1).toString(), a.at(2).toString());
        }
    } else if (t == QLatin1String("bye")) {
        m_sock.disconnectFromServer();
    }
}

} // namespace abp::remote
