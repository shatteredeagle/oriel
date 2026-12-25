// SPDX-License-Identifier: MIT
#include "stream_proxy.h"
#include "request_gate.h"
#include "safe_redirect.h"
#include <QCryptographicHash>
#include <QFileInfo>
#include <QHostAddress>
#include <QNetworkReply>
#include <QPointer>
#include <QTcpSocket>
#include <QUrlQuery>

namespace abp {

namespace {
constexpr qint64 kHighWater = 512 * 1024;   // do not queue more than this on the player's socket
constexpr int kMaxUrls = 64;
}

// One player request: read the request head, issue the upstream request, relay head and body, close.
class StreamProxy::Conn : public QObject {
public:
    Conn(StreamProxy *owner, QTcpSocket *sock) : QObject(sock), m_owner(owner), m_sock(sock)
    {
        connect(sock, &QTcpSocket::readyRead, this, [this] { onData(); });
        connect(sock, &QTcpSocket::disconnected, this, [this] { dropUpstream(); m_sock->deleteLater(); });
        connect(sock, &QTcpSocket::bytesWritten, this, [this] { pump(); });
    }

private:
    void onData()
    {
        if (m_started) return;
        m_buf += m_sock->readAll();
        const int end = m_buf.indexOf("\r\n\r\n");
        if (end < 0) { if (m_buf.size() > 16384) reply(431, "Request Header Fields Too Large"); return; }
        m_started = true;
        const QList<QByteArray> lines = m_buf.left(end).split('\n');
        const QList<QByteArray> first = lines.value(0).trimmed().split(' ');
        if (first.size() < 2 || (first[0] != "GET" && first[0] != "HEAD")) { reply(405, "Method Not Allowed"); return; }
        QByteArray range;
        for (const QByteArray &l : lines.mid(1)) {
            const int c = l.indexOf(':');
            if (c > 0 && l.left(c).trimmed().toLower() == "range") range = l.mid(c + 1).trimmed();
        }
        QString id = QString::fromLatin1(first[1]);
        id = id.mid(id.lastIndexOf(QLatin1Char('/')) + 1);
        id = id.left(id.indexOf(QLatin1Char('.')));
        const QUrl real = m_owner->m_urls.value(id);
        if (real.isEmpty()) { reply(404, "Not Found"); return; }
        QNetworkRequest req(m_owner->withCurrentToken(real));
        req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("oriel"));
        if (!range.isEmpty()) req.setRawHeader("Range", range);
        prepareRedirects(req);   // same-host guard (safe_redirect.h): a redirect elsewhere would carry the gateway headers along
        m_head = first[0] == "HEAD";
        m_up = m_head ? m_owner->m_nam->head(req) : m_owner->m_nam->get(req);
        guardRedirects(m_up);
        ++m_owner->m_connections;
        m_up->setReadBufferSize(1 << 20);
        connect(m_up, &QNetworkReply::metaDataChanged, this, [this] { sendHead(); });
        connect(m_up, &QNetworkReply::readyRead, this, [this] { sendHead(); pump(); });
        connect(m_up, &QNetworkReply::finished, this, [this] { sendHead(); pump(); m_done = true; finishIfDrained(); });
    }

    void reply(int status, const char *text)
    {
        m_started = m_headSent = m_done = true;
        m_sock->write("HTTP/1.1 " + QByteArray::number(status) + " " + text + "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
        m_sock->disconnectFromHost();
    }

    void sendHead()
    {
        if (m_headSent || !m_up) return;
        int status = m_up->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (!status && !m_up->isFinished()) return;     // no head yet
        bool bad = !status || (status >= 300 && status < 400);   // unreachable, or a redirect that was refused (off-host, or the gateway's login page)
        if (bad) status = 502;
        m_headSent = true;
        QByteArray h = "HTTP/1.1 " + QByteArray::number(status) + " " + (bad ? QByteArray("Bad Gateway") : m_up->attribute(QNetworkRequest::HttpReasonPhraseAttribute).toByteArray()) + "\r\n";
        for (const char *name : {"Content-Type", "Content-Length", "Content-Range", "Accept-Ranges", "ETag", "Last-Modified"})
            if (m_up->hasRawHeader(name)) h += QByteArray(name) + ": " + m_up->rawHeader(name) + "\r\n";
        if (status >= 400 || status == 502) h += "Content-Length: 0\r\n";
        h += "Connection: close\r\n\r\n";
        m_sock->write(h);
        m_errorBody = status >= 400;
    }

    void pump()
    {
        if (!m_up || !m_headSent) return;
        while (m_sock->bytesToWrite() < kHighWater && m_up->bytesAvailable() > 0) {
            const QByteArray d = m_up->read(64 * 1024);
            if (d.isEmpty()) break;
            if (!m_errorBody && !m_head) m_sock->write(d);
        }
        finishIfDrained();
    }

    void finishIfDrained()
    {
        if (m_done && m_up && m_up->bytesAvailable() == 0 && m_headSent) {
            dropUpstream();
            m_sock->disconnectFromHost();   // flushes what is queued first
        }
    }

    void dropUpstream()
    {
        if (!m_up) return;
        QNetworkReply *r = m_up;
        m_up = nullptr;
        r->disconnect(this);
        r->abort();
        r->deleteLater();
    }

    StreamProxy *m_owner;
    QTcpSocket *m_sock;
    QPointer<QNetworkReply> m_up;
    QByteArray m_buf;
    bool m_started = false, m_headSent = false, m_done = false, m_head = false, m_errorBody = false;
};

StreamProxy::StreamProxy(QObject *parent, QNetworkAccessManager *nam) : QObject(parent), m_nam(nam ? nam : makeNam(this))
{
    connect(&m_server, &QTcpServer::newConnection, this, &StreamProxy::onConnection);
}

bool StreamProxy::start()
{
    return m_server.isListening() || m_server.listen(QHostAddress::LocalHost, 0);
}

QUrl StreamProxy::wrap(const QUrl &real)
{
    if (!m_server.isListening() || real.isEmpty()) return {};
    const QString id = QString::fromLatin1(QCryptographicHash::hash(real.toEncoded(), QCryptographicHash::Sha1).toHex());
    if (!m_urls.contains(id)) {
        m_urls.insert(id, real);
        m_order.append(id);
        while (m_order.size() > kMaxUrls) m_urls.remove(m_order.takeFirst());
    }
    const QString ext = QFileInfo(real.path()).suffix();
    return QUrl(QStringLiteral("http://127.0.0.1:%1/s/%2%3").arg(port()).arg(id, ext.isEmpty() ? QString() : QLatin1Char('.') + ext));
}

QUrl StreamProxy::withCurrentToken(const QUrl &real) const
{
    if (!m_tokenProvider) return real;
    QUrlQuery q(real.query());
    if (!q.hasQueryItem(QStringLiteral("token"))) return real;
    const QString cur = m_tokenProvider();
    if (cur.isEmpty() || q.queryItemValue(QStringLiteral("token")) == cur) return real;
    q.removeAllQueryItems(QStringLiteral("token"));
    q.addQueryItem(QStringLiteral("token"), cur);
    QUrl u = real;
    u.setQuery(q);
    qInfo("auth: stream relay uses the refreshed access token");
    return u;
}

bool StreamProxy::needed(const QUrl &u)
{
    RequestGate &g = RequestGate::instance();
    return g.hasCredential() && g.allows(u.host()) && (u.scheme() == QLatin1String("http") || u.scheme() == QLatin1String("https"));
}

void StreamProxy::onConnection()
{
    while (QTcpSocket *s = m_server.nextPendingConnection()) new Conn(this, s);
}

} // namespace abp
