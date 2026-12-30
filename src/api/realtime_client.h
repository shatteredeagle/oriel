// SPDX-License-Identifier: MIT
// Audiobookshelf's realtime channel: a minimal socket.io v4 client (engine.io v4, websocket transport only) over QWebSocket.
//   open packet `0{"sid","pingInterval","pingTimeout"}` -> we send `40` (connect the default namespace) -> the server answers
//   `40{"sid"}` -> we send `42["auth","<access token>"]` -> the server answers `42["init",...]` (or `42["auth_failed"]`).
//   The server pings (`2`), we pong (`3`); no ping within interval + timeout = a dead link, reconnect.
// Events we use: user_item_progress_updated {id, deviceDescription?, data:{libraryItemId, currentTime, progress, lastUpdate,
// isFinished, ebookLocation, ebookProgress}} (a playback session synced: another device, or this one, moved a position) and
// user_updated {..., mediaProgress:[...]} (PATCH /api/me/progress). Everything else is ignored. Verified against ABS 2.39.0.
// Reconnects with backoff (1 s doubling to 60 s, jittered), re-authenticates with a refreshed token after auth_failed,
// and never logs the token. The handshake carries AbsClient's extra headers.
#pragma once
#include "abs_client.h"
#include <QElapsedTimer>
#include <QTimer>
#include <QUrl>
#include <QWebSocket>

namespace abp {

class RealtimeClient : public QObject {
    Q_OBJECT
public:
    enum class State { Stopped, Connecting, Handshake, Authenticating, Online, Backoff };
    Q_ENUM(State)

    explicit RealtimeClient(AbsClient *client, QObject *parent = nullptr);
    ~RealtimeClient() override;

    void start();                  // connect (and stay connected, reconnecting) while signed in
    void stop();                   // close and stay closed
    void reconnectNow();           // the network changed: drop the socket (if any) and connect right away
    bool isRunning() const { return m_state != State::Stopped; }
    bool isOnline() const { return m_state == State::Online; }
    State state() const { return m_state; }
    QUrl socketUrl() const;        // ws(s)://host[:port][/prefix]/socket.io/?EIO=4&transport=websocket
    void setBackoff(int minMs, int maxMs) { m_minBackoff = minMs; m_maxBackoff = maxMs; }
    // While the gateway in front of the server refuses us (Cloudflare Access), reconnects wait at least this long.
    void setBlockedBackoff(int ms) { m_blockedBackoff = ms; }
    int reconnects() const { return m_reconnects; }
    // One line about the current (or last) socket for the log: handshake timings, frame counts, age of the last frame, worst event-loop
    // stall, app state. It tells a dead network path (no frames, loop fine) from a starved app (loop stalled) when a link keeps dropping.
    QString linkSummary() const;
    int framesReceived() const { return m_framesRx; }
    int pingsReceived() const { return m_pingsRx; }
    int pingIntervalMs() const { return m_pingInterval; }
    int pingTimeoutMs() const { return m_pingTimeout; }

    // Pure: the packet layer, public for tests.
    struct Packet { QChar type; QChar sub; QString payload; };   // engine.io type, socket.io sub-type (message packets only)
    static Packet parsePacket(const QString &text);

signals:
    void onlineChanged(bool online);
    // Another (or this) device moved a position. `device` is the server's description of it, empty when it sent none.
    void progressUpdated(const QString &bookId, const abp::BookProgress &progress, const QString &device);
    // user_updated carries the whole progress list. The server sends it after PATCH /api/me/progress (a client that sets a position
    // without a playback session, a script, an import) and for bookmark changes; session syncs use progressUpdated above.
    void progressListUpdated(const QHash<QString, abp::BookProgress> &all);

private:
    void connectNow();
    void teardown();
    void scheduleReconnect();
    void onOpen(const QString &payload);
    void onEvent(const QString &payload);
    void setState(State s);
    void armWatchdog();
    void failAuth();

    AbsClient *m_client;
    QWebSocket *m_ws = nullptr;
    State m_state = State::Stopped;
    QTimer m_retry, m_watchdog;
    int m_blockedBackoff = 120000, m_minBackoff = 1000, m_maxBackoff = 60000, m_attempt = 0, m_reconnects = 0;
    bool m_revokedClose = false;   // the last socket closed with 4401 (Oriel gateway: device revoked)
    int m_pingInterval = 25000, m_pingTimeout = 20000;
    bool m_triedRefresh = false;
    // Per-socket diagnostics, reset in connectNow().
    QElapsedTimer m_sinceConnect, m_sinceLastRx, m_beat;
    QTimer m_heartbeat;
    int m_framesRx = 0, m_pingsRx = 0, m_pongsTx = 0, m_maxLagMs = 0;
    qint64 m_bytesRx = 0;
};

} // namespace abp
