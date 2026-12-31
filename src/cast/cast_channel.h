// SPDX-License-Identifier: MIT
// CastChannel: one TLS connection to a Cast device (port 8009): framing, heartbeat, JSON helpers. Knows nothing about media.
// The device presents a self-signed certificate, so the peer is not verified (docs/cast-design.md 5.3 point 1); what we send
// is the unauthenticated per-session URL, never a credential.
#pragma once
#include "cast_message.h"
#include <QJsonObject>
#include <QObject>
#include <QSslSocket>
#include <QTimer>

namespace abp::cast {

class CastChannel : public QObject {
    Q_OBJECT
public:
    struct Options {
        int pingMs = 5000;        // our PING interval (the device also pings us and expects PONG)
        int silenceMs = 15000;    // nothing received for this long: the link is dead
        int connectTimeoutMs = 8000;
        bool verifyPeer = false;  // tests only; real devices use self-signed certificates
    };
    explicit CastChannel(QObject *parent = nullptr) : CastChannel(Options(), parent) {}
    explicit CastChannel(const Options &opts, QObject *parent = nullptr);
    ~CastChannel() override;

    void connectTo(const QString &host, quint16 port = 8009);
    void close();                  // drops the connection at once (unsent bytes are lost)
    void closeGracefully();        // flushes what was sent, then closes (a final STOP or CLOSE still reaches the device)
    bool isOpen() const { return m_open; }
    // Sends a JSON payload on a namespace. False when the channel is not open.
    bool send(const QString &destination, const char *ns, const QJsonObject &payload);

signals:
    void opened();
    void closed(const QString &reason);                        // after opened() or instead of it (connect failure)
    void message(const abp::cast::CastMessage &m, const QJsonObject &json);   // PING/PONG are handled here, not delivered

private:
    void onReadyRead();
    void onSocketError();
    void down(const QString &reason);

    Options m_opts;
    QSslSocket m_sock;
    FrameDecoder m_dec;
    QTimer m_ping, m_watch, m_connectTimeout;
    qint64 m_lastRx = 0;
    bool m_open = false, m_wasUp = false, m_reported = true;
};

} // namespace abp::cast
