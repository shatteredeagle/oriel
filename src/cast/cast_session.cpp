// SPDX-License-Identifier: MIT
#include "cast_session.h"
#include "cast_log.h"
#include <QDateTime>
#include <QJsonArray>
#include <QMetaEnum>
#include <algorithm>

namespace abp::cast {

namespace {
QString s(const char *c) { return QString::fromLatin1(c); }
}

CastSession::CastSession(const Options &opts, QObject *parent) : QObject(parent), m_opts(opts), m_chan(opts.channel)
{
    m_phase.setSingleShot(true);
    m_retry.setSingleShot(true);
    m_drift.setInterval(m_opts.driftCheckMs);
    connect(&m_chan, &CastChannel::opened, this, &CastSession::onOpened);
    connect(&m_chan, &CastChannel::closed, this, &CastSession::onClosed);
    connect(&m_chan, &CastChannel::message, this, &CastSession::onMessage);
    connect(&m_drift, &QTimer::timeout, this, [this] { if (m_state == State::Ready && m_mediaSessionId && !m_loading) requestStatus(); });
    connect(&m_retry, &QTimer::timeout, this, &CastSession::tryReconnect);
    connect(&m_phase, &QTimer::timeout, this, [this] {
        switch (m_state) {
        case State::Connecting: giveUp(QStringLiteral("The device did not answer.")); break;
        case State::Launching:
            setState(State::Connected);
            failLoad(QStringLiteral("The device did not start the player."), false);
            break;
        case State::Ready:
            if (m_loading) failLoad(QStringLiteral("The device took too long to start playing."), false);
            break;
        case State::Reconnecting:   // this attempt connected but got no status in time: end it, the retry timer starts the next
            m_chan.close();
            m_attempt = false;
            break;
        default: break;
        }
    });
}

CastSession::~CastSession() { m_chan.close(); }

void CastSession::setState(State st)
{
    if (st == m_state) return;
    const QMetaEnum en = QMetaEnum::fromType<State>();
    qInfo("cast: state %s -> %s", en.valueToKey(int(m_state)), en.valueToKey(int(st)));
    m_state = st;
    if (st == State::Ready && m_mediaSessionId && !m_loading) m_drift.start(); else if (st != State::Ready) m_drift.stop();
    emit stateChanged(st);
}

void CastSession::resetMedia()
{
    m_mediaSessionId = 0;
    m_loading = false;
    m_pendingLoad.reset();
    m_lastLoad.reset();
    m_stopOnLoad = false;
    m_after = {};
    m_playing = false;
    m_loggedState.clear(); m_loggedIdle.clear();
    m_drift.stop();
}

void CastSession::open(const QString &host, quint16 port)
{
    m_chan.close();
    m_retry.stop(); m_phase.stop();
    m_host = host;
    m_port = port;
    qInfo("cast: opening a session to %s:%u (app %s)", qPrintable(host), unsigned(port), qPrintable(m_opts.appId));
    m_closing = false;
    m_attempt = false;
    m_sessionId.clear(); m_transportId.clear();
    resetMedia();
    setState(State::Connecting);
    m_chan.connectTo(host, port);
}

void CastSession::close(bool stopApp)
{
    m_closing = true;
    qInfo("cast: session closed by the app (stop app %s, was %s)", stopApp ? "yes" : "no", m_chan.isOpen() ? "connected" : "not connected");
    m_retry.stop(); m_phase.stop(); m_drift.stop();
    if (m_chan.isOpen()) {
        if (stopApp && !m_sessionId.isEmpty())
            request(s(kReceiverId), kNsReceiver, {{"type", "STOP"}, {"sessionId", m_sessionId}});
        m_chan.send(s(kReceiverId), kNsConnection, {{"type", "CLOSE"}});
        m_chan.closeGracefully();
    } else {
        m_chan.close();
    }
    m_sessionId.clear(); m_transportId.clear();
    resetMedia();
    setState(State::Disconnected);
}

int CastSession::request(const QString &dst, const char *ns, QJsonObject payload)
{
    const int id = m_nextId++;
    payload.insert("requestId", id);
    m_chan.send(dst, ns, payload);
    return id;
}

void CastSession::onOpened()
{
    m_chan.send(s(kReceiverId), kNsConnection, {{"type", "CONNECT"}});
    const int id = request(s(kReceiverId), kNsReceiver, {{"type", "GET_STATUS"}});
    qInfo("cast: CONNECT to the receiver and GET_STATUS sent (request %d)", id);
    m_phase.start(m_opts.requestTimeoutMs);
}

void CastSession::onClosed(const QString &reason)
{
    if (m_closing) return;
    qInfo("cast: connection closed in state %s: %s", QMetaEnum::fromType<State>().valueToKey(int(m_state)), qPrintable(reason));
    m_phase.stop(); m_drift.stop();
    switch (m_state) {
    case State::Connecting:
    case State::Disconnected:
        giveUp(reason);
        break;
    case State::Reconnecting:
        m_attempt = false;   // that attempt failed; the retry timer tries again until the window ends
        break;
    default:
        m_reconnectDeadline = QDateTime::currentMSecsSinceEpoch() + m_opts.reconnectWindowMs;
        m_reconnectDelay = m_opts.reconnectDelayMs;
        m_attempts = 0;
        qInfo("cast: will try to reconnect for %d ms (first retry in %d ms)", m_opts.reconnectWindowMs, m_reconnectDelay);
        setState(State::Reconnecting);
        emit reconnecting();
        m_retry.start(m_reconnectDelay);
        break;
    }
}

void CastSession::tryReconnect()
{
    if (m_state != State::Reconnecting) return;
    if (QDateTime::currentMSecsSinceEpoch() > m_reconnectDeadline) { giveUp(QStringLiteral("Lost the connection to the device.")); return; }
    m_reconnectDelay = std::min(m_reconnectDelay * 2, 2000);
    m_retry.start(m_reconnectDelay);
    qInfo("cast: reconnect attempt %d (%s), next check in %d ms", ++m_attempts, m_attempt ? "previous attempt still connecting" : "connecting", m_reconnectDelay);
    // An attempt still connecting (a slow handshake) is left alone: connectTo() would abort it and start over, and the device
    // would see two connections for one drop.
    if (m_attempt) return;
    m_attempt = true;
    m_chan.connectTo(m_host, m_port);
}

void CastSession::giveUp(const QString &why)
{
    qInfo("cast: session lost: %s", qPrintable(why));
    m_retry.stop(); m_phase.stop(); m_drift.stop();
    m_attempt = false;
    m_closing = true;
    m_chan.close();
    m_sessionId.clear(); m_transportId.clear();
    resetMedia();
    setState(State::Disconnected);
    emit lost(why);
}

void CastSession::onMessage(const CastMessage &m, const QJsonObject &j)
{
    if (m.ns == QLatin1String(kNsReceiver)) {
        const QString t = j.value("type").toString();
        if (t == QLatin1String("RECEIVER_STATUS")) onReceiverStatus(j);
        else if (t == QLatin1String("LAUNCH_ERROR")) {
            qInfo("cast: LAUNCH_ERROR for request %d, reason \"%s\"", j.value("requestId").toInt(), qPrintable(castScrub(j.value("reason").toString())));
            if (m_state == State::Launching) setState(State::Connected);
            failLoad(QStringLiteral("The device could not start the player."), true);
        }
    } else if (m.ns == QLatin1String(kNsMedia)) {
        onMediaStatus(j);
    } else if (m.ns == QLatin1String(kNsConnection)) {
        if (j.value("type").toString() == QLatin1String("CLOSE") && !m_transportId.isEmpty() && m.source == m_transportId && m_state == State::Ready) {
            qInfo("cast: the player on the device sent CLOSE");
            giveUp(QStringLiteral("The player on the device was closed."));
        }
    }
}

void CastSession::onReceiverStatus(const QJsonObject &j)
{
    const QJsonObject st = j.value("status").toObject();
    const QJsonObject vol = st.value("volume").toObject();
    if (vol.contains("level")) emit deviceVolume(vol.value("level").toDouble(), vol.value("muted").toBool());

    QJsonObject app;
    for (const QJsonValue &v : st.value("applications").toArray())
        if (v.toObject().value("appId").toString() == m_opts.appId) { app = v.toObject(); break; }
    const QString sid = app.value("sessionId").toString(), tid = app.value("transportId").toString();
    qInfo("cast: RECEIVER_STATUS in state %s: %d app(s) running, ours %s, volume %s", QMetaEnum::fromType<State>().valueToKey(int(m_state)),
          int(st.value("applications").toArray().size()), app.isEmpty() ? "not running" : "running", vol.contains("level") ? "reported" : "not reported");

    switch (m_state) {
    case State::Connecting:
        m_phase.stop();
        qInfo("cast: the device answered, ready for a load");
        setState(State::Connected);
        emit deviceReady();
        if (m_pendingLoad) ensureApp();
        break;
    case State::Reconnecting:
        m_phase.stop(); m_retry.stop();
        m_attempt = false;
        if (m_sessionId.isEmpty()) {
            qInfo("cast: reconnected, no player was running");
            setState(State::Connected);
            emit reconnected();
            resumeAfterReconnect();
        } else if (!sid.isEmpty() && sid == m_sessionId && !tid.isEmpty()) {
            m_transportId = tid;
            m_chan.send(m_transportId, kNsConnection, {{"type", "CONNECT"}});
            qInfo("cast: reconnected, the player on the device is still ours");
            setState(State::Ready);
            emit reconnected();
            requestStatus();
            resumeAfterReconnect();
        } else {
            giveUp(QStringLiteral("The device is no longer playing from this app."));
        }
        break;
    case State::Launching:
        if (!sid.isEmpty() && !tid.isEmpty()) attach(sid, tid);
        break;
    case State::Ready:
        if (sid.isEmpty() || sid != m_sessionId) giveUp(QStringLiteral("Another app or device took over the speaker."));
        break;
    default: break;
    }
}

// A load that was waiting, or whose answer the lost connection swallowed, goes out again (and its timeout runs again).
void CastSession::resumeAfterReconnect()
{
    if (!m_loading) return;
    if (!m_pendingLoad && m_lastLoad) m_pendingLoad = m_lastLoad;
    if (m_pendingLoad) ensureApp();
}

void CastSession::attach(const QString &sessionId, const QString &transportId)
{
    m_sessionId = sessionId;
    m_transportId = transportId;
    qInfo("cast: app launched, session and transport id obtained (CONNECT to the transport sent)");
    m_phase.stop();
    m_chan.send(m_transportId, kNsConnection, {{"type", "CONNECT"}});   // required before media messages (C0)
    setState(State::Ready);
    if (m_pendingLoad) scheduleLoad();
}

void CastSession::ensureApp()
{
    if (m_state == State::Ready) { scheduleLoad(); return; }
    if (m_state != State::Connected) return;
    const int id = request(s(kReceiverId), kNsReceiver, {{"type", "LAUNCH"}, {"appId", m_opts.appId}});
    qInfo("cast: LAUNCH app %s sent (request %d)", qPrintable(m_opts.appId), id);
    setState(State::Launching);
    m_phase.start(m_opts.launchTimeoutMs);
}

void CastSession::load(const LoadRequest &req)
{
    m_pendingLoad = req;
    m_loading = true;                  // statuses of the previous media are ignored from here on
    if (m_mediaSessionId) m_prevMediaSessionId = m_mediaSessionId;
    m_mediaSessionId = 0;
    m_stopOnLoad = false;
    m_loggedState.clear();
    m_after = {};
    qInfo("cast: load requested in state %s", QMetaEnum::fromType<State>().valueToKey(int(m_state)));
    if (std::abs(m_rateAsked - 1.0) > 1e-9) m_after.rate = m_rateAsked;   // a new media starts at 1x: the chosen speed goes with it
    m_drift.stop();
    switch (m_state) {
    case State::Ready: scheduleLoad(); break;
    case State::Connected: ensureApp(); break;
    case State::Disconnected: failLoad(QStringLiteral("Not connected to a device."), false); break;
    default: break;                    // Connecting, Launching, Reconnecting: continues when the state allows
    }
}

void CastSession::scheduleLoad()
{
    if (m_loadScheduled) return;
    m_loadScheduled = true;
    QTimer::singleShot(0, this, [this] { m_loadScheduled = false; sendLoad(); });
}

void CastSession::sendLoad()
{
    if (!m_pendingLoad || m_state != State::Ready) return;
    const LoadRequest r = *m_pendingLoad;
    m_lastLoad = r;
    m_pendingLoad.reset();
    QJsonObject meta{{"metadataType", 3}, {"title", r.title}};   // 3 = music track
    if (!r.artist.isEmpty()) meta.insert("artist", r.artist);
    QJsonObject media{{"contentId", r.url.toString(QUrl::FullyEncoded)}, {"streamType", "BUFFERED"},
                      {"contentType", r.contentType}, {"metadata", meta}};
    m_loadRequestId = request(m_transportId, kNsMedia, {{"type", "LOAD"}, {"sessionId", m_sessionId}, {"autoplay", r.autoplay},
                                                        {"currentTime", r.startSec}, {"media", media}});
    m_phase.start(m_opts.loadTimeoutMs);
    qInfo("cast: LOAD sent (request %d): %s, autoplay %s, start %.0f s, %s", m_loadRequestId, qPrintable(r.contentType), r.autoplay ? "yes" : "no", r.startSec,
          qPrintable(castUrlShape(r.url)));
}

void CastSession::finishLoad()
{
    m_loading = false;
    m_phase.stop();
    if (m_state == State::Ready) m_drift.start();
}

void CastSession::failLoad(const QString &why, bool refused)
{
    const bool had = m_loading || m_pendingLoad;
    qInfo("cast: load failed (%s): %s", refused ? "the device refused" : "no usable answer", qPrintable(why));
    m_loading = false;
    m_pendingLoad.reset();
    m_lastLoad.reset();
    m_stopOnLoad = false;
    m_after = {};
    m_phase.stop();
    if (had) emit loadFailed(why, refused);
}

void CastSession::sendMedia(QJsonObject payload)
{
    if (!m_mediaSessionId || m_transportId.isEmpty()) return;
    payload.insert("mediaSessionId", m_mediaSessionId);
    const int id = request(m_transportId, kNsMedia, payload);
    const QString type = payload.value("type").toString();
    if (type == QLatin1String("SEEK")) qInfo("cast: SEEK sent (request %d) to %.0f s", id, payload.value("currentTime").toDouble());
    else qInfo("cast: %s sent (request %d)", qPrintable(type), id);
}

void CastSession::play()
{
    if (m_pendingLoad) m_pendingLoad->autoplay = true;
    else if (m_loading) { m_after.play = true; qInfo("cast: PLAY queued until the load completes"); }
    else sendMedia({{"type", "PLAY"}});
}

void CastSession::pause()
{
    if (m_pendingLoad) m_pendingLoad->autoplay = false;
    else if (m_loading) { m_after.play = false; qInfo("cast: PAUSE queued until the load completes"); }
    else sendMedia({{"type", "PAUSE"}});
}

void CastSession::seek(double sec)
{
    sec = std::max(0.0, sec);
    if (m_pendingLoad) m_pendingLoad->startSec = sec;
    else if (m_loading) { m_after.seek = sec; qInfo("cast: SEEK queued until the load completes"); }
    else sendMedia({{"type", "SEEK"}, {"currentTime", sec}});
}

void CastSession::setRate(double rate)
{
    m_rateAsked = rate;
    if (m_pendingLoad || m_loading) { m_after.rate = rate; return; }
    if (!m_mediaSessionId) return;
    QJsonObject p{{"type", "SET_PLAYBACK_RATE"}, {"playbackRate", rate}, {"mediaSessionId", m_mediaSessionId}};
    m_rateRequestId = request(m_transportId, kNsMedia, p);
    qInfo("cast: SET_PLAYBACK_RATE %.2f sent (request %d)", rate, m_rateRequestId);
}

void CastSession::stopMedia()
{
    if (m_loading && !m_pendingLoad) {   // the LOAD is out and its answer is not here: stop it when it arrives, or it would start playing
        m_stopOnLoad = true;
        qInfo("cast: STOP queued until the LOAD answer arrives");
        m_after = {};
        return;
    }
    if (m_mediaSessionId) sendMedia({{"type", "STOP"}});
    resetMedia();
}

void CastSession::requestStatus()
{
    if (m_transportId.isEmpty() || m_state != State::Ready) return;
    QJsonObject p{{"type", "GET_STATUS"}};
    if (m_mediaSessionId) p.insert("mediaSessionId", m_mediaSessionId);
    request(m_transportId, kNsMedia, p);
}

void CastSession::setDeviceVolume(double level)
{
    request(s(kReceiverId), kNsReceiver, {{"type", "SET_VOLUME"}, {"volume", QJsonObject{{"level", std::clamp(level, 0.0, 1.0)}}}});
}

void CastSession::setDeviceMuted(bool muted)
{
    request(s(kReceiverId), kNsReceiver, {{"type", "SET_VOLUME"}, {"volume", QJsonObject{{"muted", muted}}}});
}

// Every change is logged; an update that changes nothing but the position (the drift check, the device's own pushes) at most every 10 s.
void CastSession::logMediaStatus(const CastMedia &cm, int requestId)
{
    const bool changed = cm.state != m_loggedState || cm.idleReason != m_loggedIdle;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (!changed && now - m_loggedAt < 10000) return;
    m_loggedState = cm.state;
    m_loggedIdle = cm.idleReason;
    m_loggedAt = now;
    qInfo("cast: media status %s: playerState %s, idleReason %s, at %.0f s, rate %.2f, request %d", changed ? "change" : "periodic", qPrintable(cm.state),
          cm.idleReason.isEmpty() ? "-" : qPrintable(cm.idleReason), cm.currentTime, cm.rate, requestId);
}

void CastSession::onMediaStatus(const QJsonObject &j)
{
    const QString t = j.value("type").toString();
    if (t == QLatin1String("LOAD_FAILED") || t == QLatin1String("LOAD_CANCELLED") || t == QLatin1String("INVALID_REQUEST")
        || t == QLatin1String("INVALID_PLAYER_STATE")) {
        qInfo("cast: %s for request %d (load request %d), detailCode %d, reason \"%s\"", qPrintable(t), j.value("requestId").toInt(), m_loadRequestId,
              j.value("detailedErrorCode").toInt(), qPrintable(castScrub(j.value("reason").toString())));
        if (m_loading && !m_pendingLoad) failLoad(t, true);
        return;
    }
    if (t != QLatin1String("MEDIA_STATUS")) return;
    if (m_loading && m_pendingLoad) return;                       // the load is not even sent yet: this is the old media
    const QJsonArray arr = j.value("status").toArray();
    QJsonObject e;
    for (const QJsonValue &v : arr) {
        const QJsonObject o = v.toObject();
        if (!m_mediaSessionId || o.value("mediaSessionId").toInt() == m_mediaSessionId) { e = o; break; }
    }
    if (e.isEmpty()) return;

    CastMedia cm;
    cm.state = e.value("playerState").toString();
    cm.idleReason = e.value("idleReason").toString();
    cm.currentTime = e.value("currentTime").toDouble();
    cm.rate = e.contains("playbackRate") ? e.value("playbackRate").toDouble() : 1.0;
    cm.duration = e.value("media").toObject().value("duration").toDouble();
    cm.mediaSessionId = e.value("mediaSessionId").toInt();

    if (m_loading) {
        if (cm.state == QLatin1String("IDLE")) {
            if (cm.idleReason == QLatin1String("ERROR")) failLoad(QStringLiteral("The device could not play this audio."), true);
            return;                                               // CANCELLED or INTERRUPTED: the old media going away
        }
        // The answer to our LOAD echoes its request id; a status that does not may only complete the load when it is not the media of
        // the load before (its late statuses would otherwise start the new book with the old book's position).
        if (j.value("requestId").toInt() != m_loadRequestId && cm.mediaSessionId == m_prevMediaSessionId) return;
        m_mediaSessionId = cm.mediaSessionId;
        finishLoad();
        if (m_stopOnLoad) {
            m_stopOnLoad = false;
            sendMedia({{"type", "STOP"}});
            resetMedia();
            return;
        }
        const After a = m_after;
        m_after = {};
        if (a.rate) setRate(*a.rate);
        if (a.seek) seek(*a.seek);
        if (a.play) { if (*a.play) play(); else pause(); }
        // The status of a load that has commands queued behind it would show a state the caller is about to change: the
        // answer to the last queued command follows within milliseconds.
        if (a.rate || a.seek || a.play) return;
    } else if (m_mediaSessionId && cm.mediaSessionId != m_mediaSessionId) {
        return;
    }
    if (m_rateRequestId && cm.state == QLatin1String("PLAYING") && j.value("requestId").toInt() == m_rateRequestId) {
        m_rateRequestId = 0;
        if (std::abs(cm.rate - m_rateAsked) > 0.02) emit rateUnsupported();
    }
    m_playing = cm.state == QLatin1String("PLAYING");
    logMediaStatus(cm, j.value("requestId").toInt());
    emit mediaStatus(cm);
}

} // namespace abp::cast
