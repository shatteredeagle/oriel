// SPDX-License-Identifier: MIT
// Minimal HTTP/1.1 file server on 127.0.0.1 with Range support and fault injection, for the download tests.
#pragma once
#include <QHostAddress>
#include <QList>
#include <QMap>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>

struct SeenGet {
    QByteArray path, range, auth, ifRange;
};

class MockHttp : public QObject {
public:
    struct Route {
        QByteArray body;
        bool ignoreRange = false;     // always answer 200 with the whole body
        qint64 dropAfter = -1;        // send this many body bytes, then close the connection
        qint64 extraBytes = 0;        // append junk beyond the advertised Content-Length (corrupt)
        int status = 0;               // forced status (e.g. 404) with a tiny body
        int bytesPerTick = 0;         // throttle: bytes per 4 ms tick; 0 = send at once
        QByteArray etag;              // sent as ETag; a Range request with an If-Range that differs gets the whole body (200)
    };
    QMap<QByteArray, Route> routes;   // key: path without query
    QByteArray requiredToken;         // when set, "Authorization: Bearer <it>" is required
    QList<SeenGet> seen;

    explicit MockHttp(QObject *parent = nullptr) : QObject(parent)
    {
        connect(&m_srv, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket *s = m_srv.nextPendingConnection()) {
                connect(s, &QTcpSocket::readyRead, this, [this, s] { onData(s); });
                connect(s, &QTcpSocket::disconnected, this, [this, s] { m_conns.remove(s); s->deleteLater(); });
            }
        });
        m_srv.listen(QHostAddress::LocalHost, 0);
        m_tick.setInterval(4);
        connect(&m_tick, &QTimer::timeout, this, &MockHttp::pump);
    }
    ~MockHttp() override
    {
        // The sockets are children of m_srv and their `disconnected` lambda touches m_conns. Members are destroyed before
        // the QObject base deletes children, so a live socket would fire into an already-freed m_conns (heap corruption).
        m_tick.stop();
        m_srv.close();
        const auto socks = m_srv.findChildren<QTcpSocket *>();
        for (QTcpSocket *s : socks) { s->disconnect(this); s->abort(); delete s; }
        m_conns.clear();
        m_in.clear();
    }
    QString base() const { return QStringLiteral("http://127.0.0.1:%1").arg(m_srv.serverPort()); }
    int count(const QByteArray &path) const { int n = 0; for (const auto &g : seen) n += g.path == path; return n; }
    void closeAll() { for (auto *s : m_conns.keys()) s->abort(); m_conns.clear(); }

    static QByteArray pattern(int n, int seed)
    {
        QByteArray b(n, 0);
        for (int i = 0; i < n; ++i) b[i] = char((i * 31 + seed * 17 + (i >> 8)) & 0xff);
        return b;
    }

private:
    struct Conn { QByteArray out; qint64 pos = 0; int perTick = 0; qint64 limit = -1; };

    void onData(QTcpSocket *s)
    {
        QByteArray &buf = m_in[s];
        buf += s->readAll();
        const int end = buf.indexOf("\r\n\r\n");
        if (end < 0) return;
        const QList<QByteArray> lines = buf.left(end).split('\n');
        buf.clear();
        const QList<QByteArray> rl = lines.value(0).trimmed().split(' ');
        QMap<QByteArray, QByteArray> h;
        for (int i = 1; i < lines.size(); ++i) {
            const int c = lines[i].indexOf(':');
            if (c > 0) h[lines[i].left(c).trimmed().toLower()] = lines[i].mid(c + 1).trimmed();
        }
        QByteArray path = rl.value(1);
        const int q = path.indexOf('?');
        if (q >= 0) path = path.left(q);
        seen.append({path, h.value("range"), h.value("authorization"), h.value("if-range")});

        if (!requiredToken.isEmpty() && h.value("authorization") != "Bearer " + requiredToken) {
            reply(s, 401, "Unauthorized", {});
            return;
        }
        auto it = routes.constFind(path);
        if (it == routes.constEnd()) { reply(s, 404, "Not Found", {}); return; }
        const Route &r = it.value();
        if (r.status) { reply(s, r.status, "Err", {}); return; }

        qint64 start = 0, endPos = r.body.size() - 1;
        bool partial = false;
        const QByteArray range = h.value("range");
        const QByteArray ifRange = h.value("if-range");
        if (!range.isEmpty() && !r.ignoreRange && range.startsWith("bytes=") && (ifRange.isEmpty() || ifRange == r.etag)) {
            const QList<QByteArray> p = range.mid(6).split('-');
            start = p.value(0).toLongLong();
            if (!p.value(1).isEmpty()) endPos = qMin<qint64>(endPos, p.value(1).toLongLong());
            if (start >= r.body.size()) {
                reply(s, 416, "Range Not Satisfiable", {{"Content-Range", "bytes */" + QByteArray::number(r.body.size())}});
                return;
            }
            partial = true;
        }
        QByteArray body = r.body.mid(start, endPos - start + 1);
        QByteArray head = partial ? "HTTP/1.1 206 Partial Content\r\n" : "HTTP/1.1 200 OK\r\n";
        head += "Content-Type: application/octet-stream\r\nAccept-Ranges: bytes\r\nConnection: close\r\n";
        head += "Content-Length: " + QByteArray::number(body.size()) + "\r\n";
        if (!r.etag.isEmpty()) head += "ETag: " + r.etag + "\r\n";
        if (partial)
            head += "Content-Range: bytes " + QByteArray::number(start) + "-" + QByteArray::number(endPos) + "/" + QByteArray::number(r.body.size()) + "\r\n";
        head += "\r\n";
        if (r.extraBytes > 0) body += QByteArray(r.extraBytes, 'X');
        Conn c;
        c.out = head + body;
        c.pos = 0;
        c.perTick = r.bytesPerTick;
        c.limit = r.dropAfter >= 0 ? head.size() + r.dropAfter : -1;
        m_conns[s] = c;
        pump();
        if (!m_conns.isEmpty()) m_tick.start();
    }
    void reply(QTcpSocket *s, int code, const QByteArray &text, const QList<QPair<QByteArray, QByteArray>> &extra)
    {
        QByteArray r = "HTTP/1.1 " + QByteArray::number(code) + " " + text + "\r\nContent-Length: 2\r\nConnection: close\r\n";
        for (const auto &e : extra) r += e.first + ": " + e.second + "\r\n";
        r += "\r\nno";
        s->write(r);
        s->disconnectFromHost();
    }
    void pump()
    {
        const auto socks = m_conns.keys();
        for (QTcpSocket *s : socks) {
            Conn &c = m_conns[s];
            qint64 total = c.limit >= 0 ? qMin<qint64>(c.limit, c.out.size()) : c.out.size();
            qint64 n = c.perTick > 0 ? qMin<qint64>(c.perTick, total - c.pos) : total - c.pos;
            if (n > 0) { s->write(c.out.constData() + c.pos, n); c.pos += n; }
            if (c.pos >= total) {
                if (c.limit >= 0 && c.limit < c.out.size()) s->disconnectFromHost();   // dropped mid-body
                else s->disconnectFromHost();
                m_conns.remove(s);
            }
        }
        if (m_conns.isEmpty()) m_tick.stop();
    }

    QTcpServer m_srv;
    QTimer m_tick;
    QMap<QTcpSocket *, QByteArray> m_in;
    QMap<QTcpSocket *, Conn> m_conns;
};
