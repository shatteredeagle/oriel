// SPDX-License-Identifier: MIT
#include "cast_channel.h"
#include <QDateTime>
#include <QJsonDocument>
#include <QSslCipher>
#include <QSslConfiguration>

namespace abp::cast {

CastChannel::CastChannel(const Options &opts, QObject *parent) : QObject(parent), m_opts(opts)
{
    m_ping.setInterval(m_opts.pingMs);
    connect(&m_ping, &QTimer::timeout, this, [this] { send(QString::fromLatin1(kReceiverId), kNsHeartbeat, {{"type", "PING"}}); });
    m_watch.setInterval(qMax(50, m_opts.silenceMs / 5));
    connect(&m_watch, &QTimer::timeout, this, [this] {
        if (m_open && QDateTime::currentMSecsSinceEpoch() - m_lastRx > m_opts.silenceMs) {
            qInfo("cast: heartbeat: nothing received from the device for %d ms (no PONG), closing", m_opts.silenceMs);
            down(QStringLiteral("The device stopped answering."));
        }
    });
    m_connectTimeout.setSingleShot(true);
    connect(&m_connectTimeout, &QTimer::timeout, this, [this] {
        qInfo("cast: TLS connect timed out after %d ms", m_opts.connectTimeoutMs);
        down(QStringLiteral("Could not reach the device."));
    });

    connect(&m_sock, &QSslSocket::encrypted, this, [this] {
        m_connectTimeout.stop();
        qInfo("cast: TLS connected (%s)", qPrintable(m_sock.sessionCipher().protocolString()));
        m_open = true;
        m_wasUp = true;
        m_lastRx = QDateTime::currentMSecsSinceEpoch();
        m_ping.start();
        m_watch.start();
        emit opened();
    });
    connect(&m_sock, &QSslSocket::readyRead, this, &CastChannel::onReadyRead);
    connect(&m_sock, &QSslSocket::errorOccurred, this, [this] { onSocketError(); });
    connect(&m_sock, &QSslSocket::disconnected, this, [this] { down(QStringLiteral("The device closed the connection.")); });
    connect(&m_sock, &QSslSocket::sslErrors, this, [this](const QList<QSslError> &errs) {
        for (const QSslError &e : errs) qInfo("cast: TLS error: %s%s", qPrintable(e.errorString()), m_opts.verifyPeer ? "" : " (ignored, the device certificate is not verified)");
        if (!m_opts.verifyPeer) m_sock.ignoreSslErrors(errs);
    });
}

CastChannel::~CastChannel()
{
    m_sock.disconnect(this);
    m_sock.abort();
}

void CastChannel::connectTo(const QString &host, quint16 port)
{
    close();
    m_dec = FrameDecoder();
    m_wasUp = false;
    m_reported = false;
    QSslConfiguration cfg = QSslConfiguration::defaultConfiguration();
    cfg.setPeerVerifyMode(m_opts.verifyPeer ? QSslSocket::VerifyPeer : QSslSocket::VerifyNone);
    m_sock.setSslConfiguration(cfg);
    m_connectTimeout.start(m_opts.connectTimeoutMs);
    qInfo("cast: TLS connect to %s:%u started", qPrintable(host), unsigned(port));
    m_sock.connectToHostEncrypted(host, port);
}

void CastChannel::close()
{
    m_ping.stop(); m_watch.stop(); m_connectTimeout.stop();
    m_open = false;
    m_reported = true;
    m_sock.blockSignals(true);   // a deliberate close is not reported as a loss
    m_sock.abort();
    m_sock.blockSignals(false);
}

void CastChannel::closeGracefully()
{
    if (!m_open) { close(); return; }
    m_ping.stop(); m_watch.stop();
    m_open = false;
    m_reported = true;
    m_sock.blockSignals(true);
    m_sock.disconnectFromHost();
    if (m_sock.state() != QAbstractSocket::UnconnectedState) m_sock.waitForBytesWritten(300);
    m_sock.abort();
    m_sock.blockSignals(false);
}

bool CastChannel::send(const QString &destination, const char *ns, const QJsonObject &payload)
{
    if (!m_open) return false;
    CastMessage m;
    m.source = QString::fromLatin1(kSenderId);
    m.destination = destination;
    m.ns = QString::fromLatin1(ns);
    m.payload = QString::fromUtf8(QJsonDocument(payload).toJson(QJsonDocument::Compact));
    const QByteArray f = frameMessage(m);
    if (f.isEmpty()) return false;
    return m_sock.write(f) == f.size();
}

void CastChannel::onReadyRead()
{
    m_lastRx = QDateTime::currentMSecsSinceEpoch();
    m_dec.feed(m_sock.readAll());
    CastMessage m;
    while (m_open && m_dec.next(&m)) {
        QJsonObject j;
        if (!m.binary) j = QJsonDocument::fromJson(m.payload.toUtf8()).object();
        if (m.ns == QLatin1String(kNsHeartbeat)) {
            if (j.value("type").toString() == QLatin1String("PING")) send(m.source, kNsHeartbeat, {{"type", "PONG"}});
            continue;
        }
        emit message(m, j);
    }
    if (m_dec.bad()) down(QStringLiteral("The device sent data this app does not understand."));
}

void CastChannel::onSocketError()
{
    qInfo("cast: socket error: %s", qPrintable(m_sock.errorString()));
    down(m_wasUp ? QStringLiteral("The connection to the device was lost.") : QStringLiteral("Could not connect to the device."));
}

void CastChannel::down(const QString &reason)
{
    if (m_reported) return;                              // one report per connection
    qInfo("cast: connection down: %s", qPrintable(reason));
    m_reported = true;
    m_open = false;
    m_ping.stop(); m_watch.stop(); m_connectTimeout.stop();
    m_sock.blockSignals(true);
    m_sock.abort();
    m_sock.blockSignals(false);
    emit closed(reason);
}

} // namespace abp::cast
