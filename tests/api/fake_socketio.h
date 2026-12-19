// SPDX-License-Identifier: MIT
// A fake Audiobookshelf socket.io endpoint (engine.io v4, websocket transport) on 127.0.0.1, enough to test RealtimeClient:
// open packet, `40` handshake, `42["auth",token]` -> `42["init",...]` or `42["auth_failed"]`, pings, pushed events.
#pragma once
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkRequest>
#include <QObject>
#include <QUrl>
#include <QWebSocket>
#include <QWebSocketServer>

class FakeSocketIo : public QObject {
public:
    explicit FakeSocketIo(QObject *parent = nullptr) : QObject(parent), m_srv("fake-abs", QWebSocketServer::NonSecureMode)
    {
        connect(&m_srv, &QWebSocketServer::newConnection, this, [this] {
            QWebSocket *s = m_srv.nextPendingConnection();
            ++connections;
            lastPath = s->requestUrl().path() + "?" + s->requestUrl().query();
            lastRequest = s->request();
            m_clients.append(s);
            connect(s, &QWebSocket::textMessageReceived, this, [this, s](const QString &t) { onText(s, t); });
            connect(s, &QWebSocket::disconnected, this, [this, s] { m_clients.removeAll(s); s->deleteLater(); });
            s->sendTextMessage(QStringLiteral("0{\"sid\":\"fakesid\",\"upgrades\":[],\"pingInterval\":%1,\"pingTimeout\":%2,\"maxPayload\":1000000}")
                                   .arg(pingIntervalMs).arg(pingTimeoutMs));
        });
        m_srv.listen(QHostAddress::LocalHost, 0);
    }
    ~FakeSocketIo() override
    {
        for (QWebSocket *c : std::as_const(m_clients)) c->disconnect(this);   // their `disconnected` handler must not run on a dying server
        m_clients.clear();
    }
    QUrl httpUrl() const { return QUrl(QStringLiteral("http://127.0.0.1:%1").arg(m_srv.serverPort())); }

    QString acceptedToken = QStringLiteral("GOOD");   // anything else gets auth_failed
    int pingIntervalMs = 25000, pingTimeoutMs = 20000;
    int connections = 0, authAttempts = 0, pongs = 0;
    QStringList received;                             // every text frame the client sent
    QString lastPath;
    QNetworkRequest lastRequest;
    QString lastAuthToken;

    bool hasClient() const { return !m_clients.isEmpty(); }
    void emitEvent(const QString &name, const QJsonObject &body)
    {
        const QString msg = QStringLiteral("42") + QString::fromUtf8(QJsonDocument(QJsonArray{name, body}).toJson(QJsonDocument::Compact));
        for (QWebSocket *c : std::as_const(m_clients)) c->sendTextMessage(msg);
    }
    void sendRaw(const QString &t) { for (QWebSocket *c : std::as_const(m_clients)) c->sendTextMessage(t); }
    void dropClients() { for (QWebSocket *c : std::as_const(m_clients)) c->close(); }
    // PATCH /api/me/progress makes the real server send the whole user instead (verified on ABS 2.39.0)
    void userUpdatedEvent(const QJsonArray &mediaProgress, const QString &token = QStringLiteral("SECRET-IN-PAYLOAD"))
    {
        emitEvent(QStringLiteral("user_updated"), QJsonObject{{"id", "u1"}, {"username", "alice"}, {"token", token}, {"mediaProgress", mediaProgress}});
    }
    void progressEvent(const QString &book, double sec, qint64 lastUpdate, const QString &device = {}, const QString &cfi = {}, double ebookProgress = 0)
    {
        QJsonObject data{{"libraryItemId", book}, {"currentTime", sec}, {"progress", sec / 10000.0}, {"lastUpdate", double(lastUpdate)},
                         {"isFinished", false}, {"ebookLocation", cfi}, {"ebookProgress", ebookProgress}};
        QJsonObject body{{"id", "prog-" + book}, {"data", data}};
        if (!device.isEmpty()) body.insert("deviceDescription", device);
        emitEvent(QStringLiteral("user_item_progress_updated"), body);
    }

private:
    void onText(QWebSocket *s, const QString &t)
    {
        received << t;
        if (t == QLatin1String("3")) { ++pongs; return; }
        if (t == QLatin1String("40")) { s->sendTextMessage(QStringLiteral("40{\"sid\":\"nssid\"}")); return; }
        if (t.startsWith(QLatin1String("42"))) {
            const QJsonArray a = QJsonDocument::fromJson(t.mid(2).toUtf8()).array();
            if (a.at(0).toString() == QLatin1String("auth")) {
                ++authAttempts;
                lastAuthToken = a.at(1).toString();
                if (lastAuthToken == acceptedToken) s->sendTextMessage(QStringLiteral("42[\"init\",{\"userId\":\"u1\",\"username\":\"alice\"}]"));
                else s->sendTextMessage(QStringLiteral("42[\"auth_failed\",{}]"));
            }
        }
    }
    QWebSocketServer m_srv;
    QList<QWebSocket *> m_clients;
};
