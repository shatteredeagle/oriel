// SPDX-License-Identifier: MIT
#include "realtime_client.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include "request_gate.h"
#include <QNetworkRequest>
#include <QRandomGenerator>
#include <algorithm>

namespace abp {

RealtimeClient::RealtimeClient(AbsClient *client, QObject *parent) : QObject(parent), m_client(client)
{
    m_retry.setSingleShot(true);
    connect(&m_retry, &QTimer::timeout, this, &RealtimeClient::connectNow);
    m_heartbeat.setInterval(1000);   // measures how late the event loop wakes us: a stalled app looks like a dead link from outside
    connect(&m_heartbeat, &QTimer::timeout, this, [this] {
        if (m_beat.isValid()) m_maxLagMs = std::max(m_maxLagMs, int(m_beat.elapsed()) - 1000);
        m_beat.restart();
    });
    m_watchdog.setSingleShot(true);
    connect(&m_watchdog, &QTimer::timeout, this, [this] {
        qInfo("realtime: no ping from the server, reconnecting (%s)", qPrintable(linkSummary()));
        teardown();
        scheduleReconnect();
    });
}

RealtimeClient::~RealtimeClient() { teardown(); }

QUrl RealtimeClient::socketUrl() const
{
    QUrl u = m_client->serverUrl();
    u.setScheme(u.scheme().compare(QLatin1String("http"), Qt::CaseInsensitive) == 0 ? QStringLiteral("ws") : QStringLiteral("wss"));
    u.setPath(u.path() + QStringLiteral("/socket.io/"));
    u.setQuery(QStringLiteral("EIO=4&transport=websocket"));
    return u;
}

RealtimeClient::Packet RealtimeClient::parsePacket(const QString &text)
{
    Packet p;
    if (text.isEmpty()) return p;
    p.type = text.at(0);
    if (p.type == QLatin1Char('4') && text.size() > 1) {
        p.sub = text.at(1);
        p.payload = text.mid(2);
    } else {
        p.payload = text.mid(1);
    }
    return p;
}

void RealtimeClient::setState(State s)
{
    if (s == m_state) return;
    const bool was = m_state == State::Online;
    m_state = s;
    if (was != (s == State::Online)) emit onlineChanged(s == State::Online);
}

void RealtimeClient::start()
{
    if (m_state != State::Stopped) return;
    m_attempt = 0;
    m_triedRefresh = false;
    connectNow();
}

void RealtimeClient::stop()
{
    m_retry.stop();
    teardown();
    setState(State::Stopped);
}

void RealtimeClient::reconnectNow()
{
    if (m_state == State::Stopped) return;
    m_retry.stop();
    teardown();
    m_attempt = 0;
    connectNow();
}

QString RealtimeClient::linkSummary() const
{
    const auto ms = [](const QElapsedTimer &t) { return t.isValid() ? QString::number(t.elapsed()) : QStringLiteral("-"); };
    return QStringLiteral("up %1 ms, ping %2/%3 ms, frames %4 (%5 bytes), pings %6, pongs sent %7, last frame %8 ms ago, max loop lag %9 ms, pending write %10, ws state %11")
        .arg(ms(m_sinceConnect)).arg(m_pingInterval).arg(m_pingTimeout).arg(m_framesRx).arg(m_bytesRx).arg(m_pingsRx).arg(m_pongsTx)
        .arg(ms(m_sinceLastRx)).arg(m_maxLagMs).arg(m_ws ? m_ws->bytesToWrite() : 0).arg(m_ws ? int(m_ws->state()) : -1);
}

void RealtimeClient::teardown()
{
    m_watchdog.stop();
    m_heartbeat.stop();
    if (!m_ws) return;
    QWebSocket *ws = m_ws;
    m_ws = nullptr;
    ws->disconnect(this);
    ws->abort();
    ws->deleteLater();
}

void RealtimeClient::connectNow()
{
    if (!m_client->hasToken() || m_client->serverUrl().isEmpty() || !m_client->serverUrl().isValid()) {
        scheduleReconnect();   // not signed in yet: look again later
        return;
    }
    teardown();
    m_framesRx = m_pingsRx = m_pongsTx = m_maxLagMs = 0;
    m_bytesRx = 0;
    m_sinceConnect.restart();
    m_sinceLastRx = QElapsedTimer();
    m_beat.restart();
    m_heartbeat.start();
    m_ws = new QWebSocket(QStringLiteral("oriel"), QWebSocketProtocol::VersionLatest, this);
    setState(State::Connecting);
    connect(m_ws, &QWebSocket::connected, this, [this] { setState(State::Handshake); armWatchdog(); });
    connect(m_ws, &QWebSocket::textMessageReceived, this, [this](const QString &t) {
        ++m_framesRx;
        m_bytesRx += t.size();
        m_sinceLastRx.restart();
        const Packet p = parsePacket(t);
        if (p.type == QLatin1Char('0')) return onOpen(p.payload);
        if (p.type == QLatin1Char('2')) {            // ping
            ++m_pingsRx;
            if (m_ws) { m_ws->sendTextMessage(QStringLiteral("3")); ++m_pongsTx; }
            return armWatchdog();
        }
        if (p.type == QLatin1Char('1')) {            // the server closes the transport
            qInfo("realtime: the server closed the transport (%s)", qPrintable(linkSummary()));
            teardown();
            return scheduleReconnect();
        }
        if (p.type != QLatin1Char('4')) return;
        if (p.sub == QLatin1Char('0')) {             // namespace connected: authenticate
            setState(State::Authenticating);
            if (m_ws)
                m_ws->sendTextMessage(QStringLiteral("42") + QString::fromUtf8(QJsonDocument(QJsonArray{QStringLiteral("auth"), m_client->token()}).toJson(QJsonDocument::Compact)));
        } else if (p.sub == QLatin1Char('2')) {
            onEvent(p.payload);
        } else if (p.sub == QLatin1Char('4')) {      // CONNECT_ERROR
            failAuth();
        }
    });
    connect(m_ws, &QWebSocket::disconnected, this, [this] {
        if (m_state == State::Stopped || !m_ws) return;
        qInfo("realtime: disconnected, close code %d \"%s\" (%s)", int(m_ws->closeCode()), qPrintable(m_client->scrub(m_ws->closeReason())), qPrintable(linkSummary()));
        // The Oriel gateway closes a socket of a revoked device with 4401 `device_revoked`: stop knocking, let the gateway session
        // say what is true (a revoked device then shows the re-pair screen) and come back only if it still has access.
        const bool revoked = int(m_ws->closeCode()) == 4401;
        teardown();
        if (revoked) { RequestGate::instance().reportGatewayRevoked(); m_revokedClose = true; }
        scheduleReconnect();
    });
    connect(m_ws, &QWebSocket::errorOccurred, this, [this](QAbstractSocket::SocketError) {
        if (!m_ws || m_state == State::Stopped) return;
        qInfo("realtime: connection error: %s (%s)", qPrintable(m_client->scrub(m_ws->errorString())), qPrintable(linkSummary()));
        teardown();
        scheduleReconnect();
    });
    QNetworkRequest req(socketUrl());
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("oriel"));
    m_client->applyExtraHeaders(req);
    m_ws->open(req);
}

void RealtimeClient::armWatchdog() { m_watchdog.start(m_pingInterval + m_pingTimeout + 2000); }

void RealtimeClient::onOpen(const QString &payload)
{
    const QJsonObject o = QJsonDocument::fromJson(payload.toUtf8()).object();
    m_pingInterval = o.value("pingInterval").toInt(25000);
    m_pingTimeout = o.value("pingTimeout").toInt(20000);
    qInfo("realtime: handshake pingInterval %d ms, pingTimeout %d ms", m_pingInterval, m_pingTimeout);
    armWatchdog();
    if (m_ws) m_ws->sendTextMessage(QStringLiteral("40"));
}

void RealtimeClient::failAuth()
{
    qInfo("realtime: the server refused the token");
    teardown();
    if (!m_triedRefresh && !m_client->refreshToken().isEmpty()) {
        m_triedRefresh = true;
        setState(State::Backoff);
        m_client->refreshAccessToken([this](bool ok) {
            if (m_state == State::Stopped) return;
            if (ok) { qInfo("realtime: token refreshed, reconnecting"); connectNow(); }
            else scheduleReconnect();
        });
        return;
    }
    scheduleReconnect();
}

void RealtimeClient::onEvent(const QString &payload)
{
    const QJsonArray arr = QJsonDocument::fromJson(payload.toUtf8()).array();
    if (arr.isEmpty()) return;
    const QString name = arr.at(0).toString();
    const QJsonObject body = arr.size() > 1 ? arr.at(1).toObject() : QJsonObject();
    if (name == QLatin1String("init")) {
        m_attempt = 0;
        m_triedRefresh = false;
        qInfo("realtime: online (%s)", qPrintable(linkSummary()));
        setState(State::Online);
    } else if (name == QLatin1String("auth_failed")) {
        failAuth();
    } else if (name == QLatin1String("user_item_progress_updated")) {
        const QJsonObject d = body.value("data").toObject();
        const QString bookId = d.value("libraryItemId").toString();
        if (bookId.isEmpty() || (!d.value("episodeId").isNull() && !d.value("episodeId").isUndefined())) return;
        BookProgress bp;
        bp.id = body.value("id").toString();
        bp.isFinished = d.value("isFinished").toBool();
        bp.progress = bp.isFinished ? 1.0 : std::clamp(d.value("progress").toDouble(), 0.0, 1.0);
        bp.currentSec = d.value("currentTime").toDouble();
        bp.ebookProgress = std::clamp(d.value("ebookProgress").toDouble(), 0.0, 1.0);
        bp.ebookLocation = d.value("ebookLocation").toString();
        bp.lastUpdate = static_cast<qint64>(d.value("lastUpdate").toDouble());
        bp.sessionId = body.value("sessionId").toString();
        QString device = body.value("deviceDescription").toString();
        if (device.contains(QLatin1String("null"))) device.clear();   // the server prints "null null / null" for a client that sent no device info
        emit progressUpdated(bookId, bp, device);
    } else if (name == QLatin1String("user_updated")) {
        const QJsonValue list = body.value("mediaProgress");
        if (list.isArray()) emit progressListUpdated(parse::mediaProgress(list.toArray()));
    }
}

void RealtimeClient::scheduleReconnect()
{
    if (m_state == State::Stopped) return;
    setState(State::Backoff);
    int ms = m_minBackoff;
    for (int i = 0; i < m_attempt && ms < m_maxBackoff; ++i) ms *= 2;
    ms = std::min(ms, m_maxBackoff);
    if (RequestGate::instance().blocked() || m_revokedClose) ms = std::max(ms, m_blockedBackoff);
    m_revokedClose = false;   // the edge said no: do not knock every few seconds
    ms += int(QRandomGenerator::global()->bounded(std::max(1, ms / 5)));   // up to 20 % jitter: no thundering herd after a server restart
    if (m_attempt < 30) ++m_attempt;
    ++m_reconnects;
    qInfo("realtime: reconnecting in %d ms", ms);
    m_retry.start(ms);
}

} // namespace abp
