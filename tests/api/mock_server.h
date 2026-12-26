// SPDX-License-Identifier: MIT
// Tiny HTTP/1.1 server on 127.0.0.1 that plays the part of Audiobookshelf using fixtures/.
#pragma once
#include <QDateTime>
#include <QDir>
#include <QLocale>
#include <QSet>
#include <QFile>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QPointer>
#include <QTimer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrl>

struct SeenRequest {
    QByteArray method, path, body;
    QMap<QByteArray, QByteArray> headers;   // lower-case names
    QJsonObject json() const { return QJsonDocument::fromJson(body).object(); }
};

class MockAbs : public QObject {
public:
    static constexpr const char *kToken = "FIXTURE.token.not-a-real-secret";
    static constexpr const char *kPassword = "secret";

    explicit MockAbs(QObject *parent = nullptr) : QObject(parent)
    {
        connect(&m_srv, &QTcpServer::newConnection, this, [this] {
            while (auto *s = m_srv.nextPendingConnection()) {
                connect(s, &QTcpSocket::readyRead, this, [this, s] { onData(s); });
                connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
            }
        });
        m_srv.listen(QHostAddress::LocalHost, 0);
    }
    QUrl url() const { return QUrl(QStringLiteral("http://127.0.0.1:%1").arg(m_srv.serverPort())); }
    QList<SeenRequest> seen;
    int forceStatus = 0;           // when set, every request gets this status with a plain-text body
    QHash<QByteArray, int> failOnce;   // path prefix -> status: the first request whose path starts with it gets that status, once
    QByteArray forceBody = "Boom";
    int replyDelayMs = 0;          // when set, every reply is written this long after its request arrived (the client sees the request as in flight)
    QHash<QByteArray, int> holdMs;  // path suffix -> ms: a request whose path ends with it is handled (recorded, answered) that much later than it arrived
    QByteArray ebookBytes = "EPUB-BYTES";       // GET /api/items/<id>/ebook
    QJsonObject ebookProgress;                  // GET /api/me/progress/<id> (empty: 404); PATCH merges into it
    bool htmlOnError = false;
    bool expressHeader = true;     // answers carry X-Powered-By: Express like the real server; off = what a proxy / WAF / captive portal sends
    int refreshStatus = 0;         // when set, POST /auth/refresh answers this status (503, 429, ...) instead of working
    // --- A1a sync tests ---
    qint64 clockSkewMs = 0;                     // the server's clock minus the test machine's, shown in the Date header
    QByteArray validToken = kToken;             // the access token the server accepts right now
    QByteArray refreshTokenValue;               // non-empty: POST /auth/refresh with this x-refresh-token yields nextAccess
    QByteArray nextAccess = "ACCESS-2";
    bool loginReturnsTokens = false;            // login answers with accessToken + refreshToken (ABS 2.26+)
    // Real ABS 2.26+ semantics: the refresh token is in the login/refresh body only when the request carried x-return-tokens /
    // x-refresh-token; otherwise it is set as the httpOnly `refresh_token` cookie, and /auth/refresh reads that cookie.
    bool absCookieSemantics = false;
    // The Oriel gateway Worker in front: request headers outside its allow-list (x-return-tokens, x-refresh-token) never arrive and
    // X-Powered-By is stripped from every answer.
    bool behindWorker = false;
    bool rotateRefresh = false;                 // each successful refresh issues a new refresh token (REFRESH-<n>)
    int refreshes = 0;
    int logouts = 0;                            // POST /logout calls, with what they carried
    QByteArray logoutRefresh, logoutBody;
    QSet<QByteArray> deadSessions;              // sync/close of these ids answers 404
    bool uniqueSessionIds = false;              // each /play answers a new session id (ses_1, ses_2, ...)
    int plays = 0;
    QJsonArray localSessions;                   // bodies of POST /api/session/local
    bool autoLastUpdate = false;                // PATCH and local sessions stamp lastUpdate with the server's clock
    int localSessionStatus = 200;
    // --- Cloudflare Access in front (docs/remote-access.md) ---
    QByteArray requireCfId, requireCfSecret;    // non-empty: a request without exactly these headers is refused by the "gateway"
    bool gatewayRedirect = false;               // refuse with 302 to <team>.cloudflareaccess.com instead of 401
    bool gatewayHeaders = false;                // refuse with a cf-access-* header instead of the bare Server: cloudflare 401
    QByteArray allResponseHeaders;              // appended to every reply, e.g. "Server: cloudflare\r\nX-Powered-By: Express\r\n" (origin behind the edge)
    QByteArray redirectTo;                      // non-empty: every request is answered 302 to this absolute URL (cross-host redirect tests)
    int gatewayHits = 0;                        // requests the gateway refused

    SeenRequest last() const { return seen.last(); }
    int count(const QByteArray &method, const QByteArray &pathPrefix) const
    {
        int n = 0;
        for (const auto &r : seen)
            n += r.method == method && r.path.startsWith(pathPrefix);
        return n;
    }

private:
    static QByteArray fixture(const char *name)
    {
        QFile f(QDir(QStringLiteral(ABP_FIXTURES_DIR)).filePath(QString::fromLatin1(name)));
        if (!f.open(QIODevice::ReadOnly))
            qFatal("missing fixture %s", name);
        return f.readAll();
    }
    void onData(QTcpSocket *s)
    {
        QByteArray &buf = m_bufs[s];
        buf += s->readAll();
        const int hdrEnd = buf.indexOf("\r\n\r\n");
        if (hdrEnd < 0)
            return;
        const QList<QByteArray> lines = buf.left(hdrEnd).split('\n');
        SeenRequest r;
        const QList<QByteArray> rl = lines.first().trimmed().split(' ');
        r.method = rl.value(0);
        r.path = rl.value(1);
        int len = 0;
        for (int i = 1; i < lines.size(); ++i) {
            const int c = lines[i].indexOf(':');
            if (c > 0)
                r.headers.insert(lines[i].left(c).trimmed().toLower(), lines[i].mid(c + 1).trimmed());
        }
        len = r.headers.value("content-length").toInt();
        if (buf.size() < hdrEnd + 4 + len)
            return;
        r.body = buf.mid(hdrEnd + 4, len);
        buf.clear();
        if (behindWorker) { r.headers.remove("x-return-tokens"); r.headers.remove("x-refresh-token"); }
        for (auto h = holdMs.constBegin(); h != holdMs.constEnd(); ++h) {
            if (!r.path.endsWith(h.key())) continue;
            QPointer<QTcpSocket> p(s);
            QTimer::singleShot(h.value(), this, [this, p, r] { if (p) { seen.append(r); reply(p, r); } });
            return;
        }
        seen.append(r);
        reply(s, r);
    }
    static QByteArray refreshCookie(const QByteArray &v) { return "Set-Cookie: refresh_token=" + v + "; Max-Age=2592000; Path=/; HttpOnly; SameSite=Lax\r\n"; }
    static QByteArray cookieValue(const QByteArray &header, const QByteArray &name)
    {
        for (const QByteArray &part : header.split(';')) {
            const QByteArray p = part.trimmed();
            if (p.startsWith(name + "=")) return p.mid(name.size() + 1);
        }
        return {};
    }
    QByteArray dateHeader() const
    {
        const QDateTime t = QDateTime::currentDateTimeUtc().addMSecs(clockSkewMs);
        return QLocale::c().toString(t, QStringLiteral("ddd, dd MMM yyyy HH:mm:ss 'GMT'")).toLatin1();
    }
    void send(QTcpSocket *s, int status, const QByteArray &body, const QByteArray &type = "application/json", const QByteArray &extra = {})
    {
        const QByteArray wire = "HTTP/1.1 " + QByteArray::number(status) + " X\r\nDate: " + dateHeader() + "\r\n" + (expressHeader && !behindWorker ? "X-Powered-By: Express\r\n" : "") + extra + allResponseHeaders + "Content-Type: " + type
                 + "\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body;
        if (replyDelayMs > 0) {
            QPointer<QTcpSocket> p(s);
            QTimer::singleShot(replyDelayMs, this, [p, wire] { if (p) { p->write(wire); p->disconnectFromHost(); } });
            return;
        }
        s->write(wire);
        s->disconnectFromHost();
    }
    void reply(QTcpSocket *s, const SeenRequest &r)
    {
        if (!requireCfId.isEmpty() && (r.headers.value("cf-access-client-id") != requireCfId || r.headers.value("cf-access-client-secret") != requireCfSecret)) {
            ++gatewayHits;
            const bool keep = expressHeader;
            expressHeader = false;          // the edge answers, not the origin: no Express header
            struct Restore { bool &r; bool v; ~Restore() { r = v; } } restore{expressHeader, keep};
            if (gatewayRedirect)
                return send(s, 302, "", "text/html", "Server: cloudflare\r\nLocation: https://team.cloudflareaccess.com/cdn-cgi/access/login/abs?kid=1\r\n");
            return send(s, 401, "<html>Unauthorized</html>", "text/html", gatewayHeaders ? "Server: cloudflare\r\nCF-Access-Domain: abs.example.com\r\n" : "Server: cloudflare\r\n");
        }
        if (!redirectTo.isEmpty()) return send(s, 302, "", "text/html", "Location: " + redirectTo + "\r\n");
        for (auto it = failOnce.begin(); it != failOnce.end(); ++it) {
            if (!r.path.startsWith(it.key())) continue;
            const int status = it.value();
            failOnce.erase(it);
            return send(s, status, "Unsupported method", "text/plain");
        }
        if (forceStatus) {
            send(s, forceStatus, htmlOnError ? QByteArray("<html>nginx</html>") : forceBody, htmlOnError ? "text/html" : "text/plain");
            return;
        }
        const QByteArray path = r.path.split('?').first();
        if (path == "/ping")
            return send(s, 200, fixture("ping.json"));
        if (path == "/login") {
            const QJsonObject b = r.json();
            const QString who = b.value("username").toString();
            if (r.method == "POST" && (who == "alice" || who == "bob") && b.value("password").toString() == kPassword)
            {
                if (!loginReturnsTokens && who == "alice") return send(s, 200, fixture("login-ok.json"));
                QJsonObject d = QJsonDocument::fromJson(fixture("login-ok.json")).object();
                QJsonObject u = d.value("user").toObject();
                u.insert("username", who);   // a second account ("bob") for the account-switch tests
                if (!loginReturnsTokens) { d.insert("user", u); return send(s, 200, QJsonDocument(d).toJson()); }
                u.insert("accessToken", QString::fromLatin1(validToken));
                u.remove("token");
                if (absCookieSemantics && r.headers.value("x-return-tokens") != "true") {
                    u.insert("refreshToken", QJsonValue::Null);
                    d.insert("user", u);
                    return send(s, 200, QJsonDocument(d).toJson(), "application/json", refreshCookie(refreshTokenValue));
                }
                u.insert("refreshToken", QString::fromLatin1(refreshTokenValue));
                d.insert("user", u);
                return send(s, 200, QJsonDocument(d).toJson());
            }
            return send(s, 401, "Invalid username or password", "text/plain");
        }
        if (path == "/auth/refresh") {
            if (refreshStatus) return send(s, refreshStatus, "Try later", "text/plain");
            const QByteArray viaHeader = r.headers.value("x-refresh-token");
            QByteArray presented = viaHeader;
            if (absCookieSemantics && presented.isEmpty()) presented = cookieValue(r.headers.value("cookie"), "refresh_token");
            if (r.method == "POST" && !refreshTokenValue.isEmpty() && presented == refreshTokenValue) {
                validToken = nextAccess;
                ++refreshes;
                if (rotateRefresh) refreshTokenValue = "REFRESH-" + QByteArray::number(refreshes + 1);
                QJsonObject u{{"accessToken", QString::fromLatin1(nextAccess)}};
                if (!absCookieSemantics || !viaHeader.isEmpty()) u.insert("refreshToken", QString::fromLatin1(refreshTokenValue));
                else u.insert("refreshToken", QJsonValue::Null);
                return send(s, 200, QJsonDocument(QJsonObject{{"user", u}}).toJson(), "application/json",
                            absCookieSemantics ? refreshCookie(refreshTokenValue) : QByteArray());
            }
            if (absCookieSemantics) return send(s, 401, QJsonDocument(QJsonObject{{"error", "Invalid refresh token"}}).toJson());
            return send(s, 401, "Invalid refresh token", "text/plain");
        }
        if (path == "/logout" && r.method == "POST") {
            ++logouts;
            logoutRefresh = r.headers.value("x-refresh-token");
            logoutBody = r.body;
            return send(s, 200, "OK", "text/plain");
        }
        if (r.headers.value("authorization") != QByteArray("Bearer ") + validToken)
            return send(s, 401, "Unauthorized", "text/plain");
        if (path == "/api/me") {
            QJsonObject me = QJsonDocument::fromJson(fixture("me.json")).object();
            me.insert("bookmarks", bookmarks);
            return send(s, 200, QJsonDocument(me).toJson());
        }
        if (path.startsWith("/api/me/item/") && path.contains("/bookmark"))
            return bookmarkRoute(s, r, path);
        if (path.startsWith("/api/items/") && path.endsWith("/ebook"))
            return send(s, 200, ebookBytes, "application/epub+zip");
        if (r.method == "GET" && path.startsWith("/api/me/progress/"))
            return ebookProgress.isEmpty() ? send(s, 404, "Not Found", "text/plain") : send(s, 200, QJsonDocument(ebookProgress).toJson());
        if (r.method == "PATCH" && path.startsWith("/api/me/progress/")) {
            const QJsonObject b = r.json();
            for (auto it = b.begin(); it != b.end(); ++it) ebookProgress.insert(it.key(), it.value());
            if (autoLastUpdate) ebookProgress.insert("lastUpdate", double(QDateTime::currentMSecsSinceEpoch() + clockSkewMs));
            return send(s, 200, "OK", "text/plain");
        }
        if (r.method == "DELETE" && path.startsWith("/api/me/progress/")) {
            deletedProgress = QString::fromLatin1(path.mid(17));
            return send(s, 200, "OK", "text/plain");
        }
        if (path.startsWith("/api/items/") && path.endsWith("/cover")) {
            const QString id = QString::fromLatin1(path.mid(11, path.size() - 11 - 6));
            if (missingCovers.contains(id))
                return send(s, 404, "not found", "text/plain");
            return send(s, 200, coverBytes, "image/webp");
        }
        if (path == "/api/libraries")
            return send(s, 200, fixture(multiLib ? "libraries-multi.json" : "libraries.json"));
        if (path == "/api/libraries/lib2/items")
            return send(s, 200, fixture("library-items-2.json"));
        if (path.startsWith("/api/libraries/") && path.endsWith("/items"))
            return send(s, 200, fixture("library-items.json"));
        if (path == "/api/items/li_fixture_threefile")
            return send(s, 200, fixture(legacy ? "item-expanded-legacy.json" : "item-expanded.json"));
        if (path == "/api/items/li_fixture_threefile/play") {
            if (!uniqueSessionIds) return send(s, 200, fixture("play-session.json"));
            QJsonObject d = QJsonDocument::fromJson(fixture("play-session.json")).object();
            d.insert("id", QStringLiteral("ses_%1").arg(++plays));
            return send(s, 200, QJsonDocument(d).toJson());
        }
        if (r.method == "POST" && path == "/api/session/local") {
            if (localSessionStatus != 200) return send(s, localSessionStatus, "Boom", "text/plain");
            localSessions.append(r.json());
            if (autoLastUpdate) ebookProgress.insert("lastUpdate", double(QDateTime::currentMSecsSinceEpoch() + clockSkewMs));
            ebookProgress.insert("currentTime", r.json().value("currentTime"));
            return send(s, 200, "OK", "text/plain");
        }
        if (path.startsWith("/api/session/") && (path.endsWith("/sync") || path.endsWith("/close"))) {
            const QByteArray sid = path.mid(13, path.lastIndexOf('/') - 13);
            if (deadSessions.contains(sid)) return send(s, 404, "Not Found", "text/plain");
            return send(s, 200, "OK", "text/plain");
        }
        send(s, 404, "Not Found", "text/plain");
    }
    void bookmarkRoute(QTcpSocket *s, const SeenRequest &r, const QByteArray &path)
    {
        const QByteArray tail = path.mid(path.indexOf("/bookmark") + 9);   // "" or "/<time>"
        const QString id = QString::fromLatin1(path.mid(13, path.indexOf("/bookmark") - 13));
        const QJsonObject b = r.json();
        auto timeOf = [](const QJsonValue &v) { return v.toDouble(-1); };
        if (r.method == "POST" || r.method == "PATCH") {
            QJsonObject nb{{"libraryItemId", id}, {"time", b.value("time")}, {"title", b.value("title")}, {"createdAt", 1742400000000.0}};
            QJsonArray out;
            bool found = false;
            for (const auto &v : bookmarks) {
                const QJsonObject o = v.toObject();
                if (o.value("libraryItemId").toString() == id && timeOf(o.value("time")) == timeOf(b.value("time"))) {
                    found = true;
                    out.append(r.method == "PATCH" ? nb : o);
                } else {
                    out.append(o);
                }
            }
            if (!found && r.method == "POST")
                out.append(nb);
            if (!found && r.method == "PATCH")
                return send(s, 404, "Not Found", "text/plain");
            bookmarks = out;
            return send(s, 200, QJsonDocument(nb).toJson());
        }
        if (r.method == "DELETE") {
            QJsonArray out;
            for (const auto &v : bookmarks) {
                const QJsonObject o = v.toObject();
                if (!(o.value("libraryItemId").toString() == id && QByteArray::number(qint64(o.value("time").toDouble())) == tail.mid(1)))
                    out.append(o);
            }
            bookmarks = out;
            return send(s, 200, "OK", "text/plain");
        }
        send(s, 404, "Not Found", "text/plain");
    }
public:
    bool legacy = false;
    bool multiLib = false;
    QJsonArray bookmarks;
    QString deletedProgress;
    QSet<QString> missingCovers;                 // item ids whose cover answers 404
    QByteArray coverBytes = "RIFF....WEBPfake-cover-bytes";
private:
    QTcpServer m_srv;
    QHash<QTcpSocket *, QByteArray> m_bufs;
};
