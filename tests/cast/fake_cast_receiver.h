// SPDX-License-Identifier: MIT
// The TLS identity is a throwaway self-signed pair made with the `openssl` command line when the first receiver starts (the repo
// never holds key material); without that tool the cast tests skip.
// A fake Cast device for ctest: a TLS server (self-signed test certificate) that speaks the Cast v2 channel the way the C0 spike saw a
// real speaker do it (docs/cast-design.md, "C0 result"). Scripted behaviours cover the error paths. Nothing here has been checked against
// a real device: it is built from the spike's notes and the protocol write-ups.
#pragma once
#include "cast_message.h"
#include <QElapsedTimer>
#include <QFile>
#include <QPointer>
#include <QProcess>
#include <QTemporaryDir>
#include <algorithm>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QSslKey>
#include <QSslServer>
#include <QSslSocket>

namespace casttest {
namespace cast = ::abp::cast;

class FakeCastReceiver : public QObject {
    Q_OBJECT
public:
    explicit FakeCastReceiver(QObject *parent = nullptr) : QObject(parent)
    {
        QSslConfiguration cfg = QSslConfiguration::defaultConfiguration();
        const Identity &id = identity();
        if (!id.cert.isNull()) cfg.setLocalCertificate(id.cert);
        if (!id.key.isNull()) cfg.setPrivateKey(id.key);
        cfg.setPeerVerifyMode(QSslSocket::VerifyNone);
        if (cfg.localCertificate().isNull() || cfg.privateKey().isNull())
            qWarning("fake cast receiver: the test certificate or key did not load (cert null: %d, key null: %d)", cfg.localCertificate().isNull(), cfg.privateKey().isNull());
        m_server.setSslConfiguration(cfg);
        connect(&m_server, &QSslServer::startedEncryptionHandshake, this, [this](QSslSocket *) { ++attempts; });
        connect(&m_server, &QSslServer::errorOccurred, this, [](QSslSocket *, QAbstractSocket::SocketError e) { qWarning() << "fake cast receiver: socket error" << e; });
        connect(&m_server, &QSslServer::sslErrors, this, [](QSslSocket *, const QList<QSslError> &errs) { for (const auto &e : errs) qWarning() << "fake cast receiver: ssl error" << e.errorString(); });
        connect(&m_server, &QSslServer::handshakeInterruptedOnError, this, [](QSslSocket *, const QSslError &e) { qWarning() << "fake cast receiver: handshake interrupted" << e.errorString(); });
        connect(&m_server, &QSslServer::pendingConnectionAvailable, this, [this] { onConnection(); });
        m_clock.start();
    }
    // False when no identity could be made (no openssl tool): the caller skips.
    static bool available() { const Identity &i = identity(); return !i.cert.isNull() && !i.key.isNull(); }
    bool listen() { return available() && m_server.listen(QHostAddress::LocalHost, 0); }
    quint16 port() const { return m_server.serverPort(); }
    void closeServer() { m_server.close(); }
    bool listening() const { return m_server.isListening(); }

    // ---- scripted behaviour ----
    bool refuseLaunch = false;        // LAUNCH answers LAUNCH_ERROR
    bool failLoad = false;            // LOAD answers LOAD_FAILED
    bool errorOnLoad = false;         // LOAD answers an IDLE status with idleReason ERROR
    bool stallHeartbeat = false;      // PINGs are not answered and the receiver stays silent
    bool ignoreRate = false;          // SET_PLAYBACK_RATE is acknowledged but the rate stays 1
    bool silentLaunch = false;        // LAUNCH is never answered
    bool silentLoad = false;          // LOAD is never answered
    double volume = 0.4;              // device volume, changed only by SET_VOLUME
    bool muted = false;
    double duration = 3600;

    // ---- what the device saw ----
    QVector<QJsonObject> received;    // every JSON payload, with "_ns" and "_dst" added
    QByteArray wire;                  // every byte received (for "no token on the wire")
    int connections = 0;              // sockets that finished their TLS handshake
    int attempts = 0;                 // sockets that started it, including attempts the sender aborted half way
    int count(const QString &type) const
    {
        int n = 0;
        for (const QJsonObject &o : received) if (o.value("type").toString() == type) ++n;
        return n;
    }
    QJsonObject last(const QString &type) const
    {
        for (int i = received.size() - 1; i >= 0; --i) if (received[i].value("type").toString() == type) return received[i];
        return {};
    }
    // the model of the media player
    QString state = QStringLiteral("IDLE");
    double rate = 1.0;
    QString appSessionId;             // empty: no app running
    double position() const
    {
        double p = m_pos;
        if (state == QLatin1String("PLAYING")) p += double(m_clock.elapsed() - m_posAt) / 1000.0 * rate;
        return std::min(p, duration);
    }

    // ---- things that happen "outside" ----
    void externalPause() { setState(QStringLiteral("PAUSED")); pushStatus(0); }
    void externalPlay() { setState(QStringLiteral("PLAYING")); pushStatus(0); }
    void finishMedia() { m_pos = duration; m_posAt = m_clock.elapsed(); state = QStringLiteral("IDLE"); m_idle = QStringLiteral("FINISHED"); pushStatus(0); m_idle.clear(); }
    void otherAppTakesOver() { appSessionId.clear(); state = QStringLiteral("IDLE"); sendReceiverStatus(0); }
    void closeTransport() { sendTo(QStringLiteral("T1"), cast::kNsConnection, {{"type", "CLOSE"}}); }
    void dropConnection() { if (m_sock) m_sock->abort(); }
    void sendRaw(const QByteArray &b) { if (m_sock) m_sock->write(b); }

private:
    struct Identity { QSslCertificate cert; QSslKey key; };
    static const Identity &identity()
    {
        static const Identity id = [] {
            Identity r;
            QTemporaryDir dir;
            if (!dir.isValid()) return r;
            const QString k = dir.filePath(QStringLiteral("k.pem")), c = dir.filePath(QStringLiteral("c.pem"));
            QProcess p;
            p.start(QStringLiteral("openssl"), {QStringLiteral("req"), QStringLiteral("-x509"), QStringLiteral("-newkey"), QStringLiteral("rsa:2048"),
                QStringLiteral("-nodes"), QStringLiteral("-keyout"), k, QStringLiteral("-out"), c, QStringLiteral("-days"), QStringLiteral("30"),
                QStringLiteral("-subj"), QStringLiteral("/CN=cast-test.invalid")});
            if (!p.waitForFinished(30000) || p.exitCode() != 0) return r;
            QFile cf(c), kf(k);
            if (!cf.open(QIODevice::ReadOnly) || !kf.open(QIODevice::ReadOnly)) return r;
            const auto certs = QSslCertificate::fromData(cf.readAll(), QSsl::Pem);
            if (!certs.isEmpty()) r.cert = certs.first();
            r.key = QSslKey(kf.readAll(), QSsl::Rsa, QSsl::Pem);
            return r;
        }();
        return id;
    }
    void onConnection()
    {
        while (auto *s = qobject_cast<QSslSocket *>(m_server.nextPendingConnection())) {
            ++connections;
            m_sock = s;
            m_dec = cast::FrameDecoder();
            connect(s, &QSslSocket::readyRead, this, [this, s] {
                const QByteArray b = s->readAll();
                wire += b;
                m_dec.feed(b);
                cast::CastMessage m;
                while (m_dec.next(&m)) handle(m);
            });
            connect(s, &QSslSocket::disconnected, s, &QObject::deleteLater);
        }
    }
    void setState(const QString &st)
    {
        m_pos = position();
        m_posAt = m_clock.elapsed();
        state = st;
    }
    void sendTo(const QString &src, const char *ns, const QJsonObject &o)
    {
        if (!m_sock || m_sock->state() != QAbstractSocket::ConnectedState) return;
        cast::CastMessage m;
        m.source = src; m.destination = QStringLiteral("sender-0"); m.ns = QString::fromLatin1(ns);
        m.payload = QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
        m_sock->write(cast::frameMessage(m));
    }
    void sendReceiverStatus(int rid)
    {
        QJsonObject st{{"volume", QJsonObject{{"level", volume}, {"muted", muted}}}};
        QJsonArray apps;
        if (!appSessionId.isEmpty())
            apps.append(QJsonObject{{"appId", "CC1AD845"}, {"displayName", "Default Media Receiver"}, {"sessionId", appSessionId}, {"transportId", "T1"}});
        st["applications"] = apps;
        sendTo(QStringLiteral("receiver-0"), cast::kNsReceiver, {{"type", "RECEIVER_STATUS"}, {"requestId", rid}, {"status", st}});
    }
    void pushStatus(int rid)
    {
        QJsonObject e{{"mediaSessionId", m_mediaSession}, {"playerState", state}, {"currentTime", position()}, {"playbackRate", rate},
                      {"media", QJsonObject{{"duration", duration}}}};
        if (!m_idle.isEmpty()) e["idleReason"] = m_idle;
        sendTo(QStringLiteral("T1"), cast::kNsMedia, {{"type", "MEDIA_STATUS"}, {"requestId", rid}, {"status", QJsonArray{e}}});
    }
    void handle(const cast::CastMessage &m)
    {
        QJsonObject j = QJsonDocument::fromJson(m.payload.toUtf8()).object();
        j["_ns"] = m.ns;
        j["_dst"] = m.destination;
        received.append(j);
        const QString t = j.value("type").toString();
        const int rid = j.value("requestId").toInt();
        if (m.ns == QLatin1String(cast::kNsHeartbeat)) {
            if (t == QLatin1String("PING") && !stallHeartbeat) sendTo(m.destination, cast::kNsHeartbeat, {{"type", "PONG"}});
            return;
        }
        if (stallHeartbeat) return;
        if (m.ns == QLatin1String(cast::kNsReceiver)) {
            if (t == QLatin1String("GET_STATUS")) sendReceiverStatus(rid);
            else if (t == QLatin1String("LAUNCH")) {
                if (silentLaunch) return;
                if (refuseLaunch) { sendTo(QStringLiteral("receiver-0"), cast::kNsReceiver, {{"type", "LAUNCH_ERROR"}, {"requestId", rid}, {"reason", "NOT_ALLOWED"}}); return; }
                appSessionId = QStringLiteral("S1");
                sendReceiverStatus(rid);
            } else if (t == QLatin1String("SET_VOLUME")) {
                const QJsonObject v = j.value("volume").toObject();
                if (v.contains("level")) volume = v.value("level").toDouble();
                if (v.contains("muted")) muted = v.value("muted").toBool();
                sendReceiverStatus(rid);
            } else if (t == QLatin1String("STOP")) {
                appSessionId.clear(); state = QStringLiteral("IDLE");
                sendReceiverStatus(rid);
            }
        } else if (m.ns == QLatin1String(cast::kNsMedia)) {
            if (t == QLatin1String("LOAD")) {
                if (silentLoad) return;
                if (failLoad) { sendTo(QStringLiteral("T1"), cast::kNsMedia, {{"type", "LOAD_FAILED"}, {"requestId", rid}, {"detailedErrorCode", 905}, {"reason", "INVALID_MEDIA"}}); return; }
                ++m_mediaSession;
                rate = 1.0;
                m_pos = j.value("currentTime").toDouble();
                m_posAt = m_clock.elapsed();
                if (errorOnLoad) { state = QStringLiteral("IDLE"); m_idle = QStringLiteral("ERROR"); pushStatus(rid); m_idle.clear(); return; }
                state = j.value("autoplay").toBool() ? QStringLiteral("PLAYING") : QStringLiteral("PAUSED");
                pushStatus(rid);
            } else if (t == QLatin1String("PLAY")) { setState(QStringLiteral("PLAYING")); pushStatus(rid); }
            else if (t == QLatin1String("PAUSE")) { setState(QStringLiteral("PAUSED")); pushStatus(rid); }
            else if (t == QLatin1String("SEEK")) { m_pos = j.value("currentTime").toDouble(); m_posAt = m_clock.elapsed(); pushStatus(rid); }
            else if (t == QLatin1String("SET_PLAYBACK_RATE")) {
                m_pos = position(); m_posAt = m_clock.elapsed();
                if (!ignoreRate) rate = j.value("playbackRate").toDouble();
                pushStatus(rid);
            } else if (t == QLatin1String("GET_STATUS")) pushStatus(rid);
            else if (t == QLatin1String("STOP")) { state = QStringLiteral("IDLE"); m_idle = QStringLiteral("CANCELLED"); pushStatus(rid); m_idle.clear(); }
        }
    }

    QSslServer m_server;
    QPointer<QSslSocket> m_sock;
    cast::FrameDecoder m_dec;
    QElapsedTimer m_clock;
    double m_pos = 0;
    qint64 m_posAt = 0;
    int m_mediaSession = 0;
    QString m_idle;
};

} // namespace casttest
