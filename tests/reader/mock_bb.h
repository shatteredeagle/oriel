// SPDX-License-Identifier: MIT
// Tiny HTTP server for the BookBridge client tests: routes "METHOD path" to canned responses.
#pragma once
#include <QHash>
#include <QList>
#include <QMap>
#include <QObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrl>

struct Canned { int status = 200; QByteArray body; QByteArray contentType = "application/json"; QByteArray etag; };
struct Seen { QByteArray method, path; QMap<QByteArray, QByteArray> headers; };

class MockBb : public QObject {
public:
    MockBb()
    {
        connect(&m_srv, &QTcpServer::newConnection, this, [this] {
            while (auto *s = m_srv.nextPendingConnection()) {
                connect(s, &QTcpSocket::readyRead, this, [this, s] { onData(s); });
                connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
            }
        });
        m_srv.listen(QHostAddress::LocalHost, 0);
    }
    QUrl base() const { return QUrl(QStringLiteral("http://127.0.0.1:%1/koreader").arg(m_srv.serverPort())); }
    QHash<QByteArray, QList<Canned>> routes;     // consumed in order; the last one repeats
    QList<Seen> seen;
    int count(const QByteArray &key) const { int n = 0; for (const Seen &s : seen) n += (s.method + " " + s.path) == key; return n; }
private:
    void onData(QTcpSocket *s)
    {
        QByteArray &buf = m_bufs[s];
        buf += s->readAll();
        const int end = buf.indexOf("\r\n\r\n");
        if (end < 0) return;
        const QList<QByteArray> lines = buf.left(end).split('\n');
        const QList<QByteArray> rl = lines[0].trimmed().split(' ');
        Seen r;
        r.method = rl.value(0);
        r.path = rl.value(1);
        for (int i = 1; i < lines.size(); ++i) {
            int c = lines[i].indexOf(':');
            if (c > 0) r.headers.insert(lines[i].left(c).trimmed().toLower(), lines[i].mid(c + 1).trimmed());
        }
        buf.clear();
        seen << r;
        const QByteArray key = r.method + " " + r.path;
        Canned c{404, "nope"};
        auto &list = routes[key];
        if (!list.isEmpty()) { c = list.first(); if (list.size() > 1) list.removeFirst(); }
        if (!c.etag.isEmpty() && r.headers.value("if-none-match") == c.etag) c = Canned{304, {}};
        QByteArray out = "HTTP/1.1 " + QByteArray::number(c.status) + " X\r\nContent-Type: " + c.contentType + "\r\nContent-Length: " + QByteArray::number(c.body.size()) + "\r\nConnection: close\r\n";
        if (!c.etag.isEmpty()) out += "ETag: " + c.etag + "\r\n";
        s->write(out + "\r\n" + c.body);
        s->disconnectFromHost();
    }
    QTcpServer m_srv;
    QHash<QTcpSocket *, QByteArray> m_bufs;
};

