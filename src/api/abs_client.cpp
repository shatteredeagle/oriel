// SPDX-License-Identifier: MIT
#include "abs_client.h"
#include "safe_redirect.h"
#include <QDateTime>
#include <QLocale>
#include <QTimeZone>
#include <QEventLoop>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkCookie>
#include <QNetworkCookieJar>
#include <QNetworkReply>
#include "request_gate.h"
#include <QNetworkRequest>
#include <QTimer>
#include <QUrlQuery>
#include <algorithm>
#include <cctype>
#include <cmath>

namespace abp {

AbsClient::AbsClient(QObject *parent, QNetworkAccessManager *nam)
    : IPlaybackBackend(parent), m_nam(nam ? nam : makeNam(this))
{
    connect(&RequestGate::instance(), &RequestGate::accessChanged, this, [this] { m_gwHoldMs = 0; m_gwHold.invalidate(); });
    qRegisterMetaType<abp::PlaybackSession>();
    qRegisterMetaType<abp::LibraryInfo>();
    qRegisterMetaType<abp::BookDetail>();
    qRegisterMetaType<abp::Bookmark>();
    qRegisterMetaType<QVector<abp::Bookmark>>();
}

void AbsClient::setServerUrl(const QUrl &url)
{
    QString s = url.toString().trimmed();
    if (!s.contains(QStringLiteral("://")))
        s.prepend(QStringLiteral("https://"));
    QUrl u(s);
    QString path = u.path();
    while (path.endsWith('/'))
        path.chop(1);
    u.setPath(path);
    u.setUserInfo(QString());   // never keep (or log, or send) credentials typed into the address
    u.setQuery(QString());
    u.setFragment(QString());
    m_base = u;
}

QUrl AbsClient::endpoint(const QString &path) const
{
    const int q = path.indexOf('?');
    QUrl u = m_base;
    u.setPath(m_base.path() + path.left(q < 0 ? path.size() : q));
    if (q >= 0)
        u.setQuery(path.mid(q + 1));
    return u;
}

QUrl AbsClient::coverUrl(const QString &bookId, int width) const
{
    QUrl u = endpoint(QStringLiteral("/api/items/%1/cover").arg(bookId));
    QUrlQuery q;
    if (width > 0)
        q.addQueryItem("width", QString::number(width));
    if (!m_token.isEmpty())
        q.addQueryItem("token", m_token);
    u.setQuery(q);
    return u;
}

QUrl AbsClient::resolveMediaUrl(const QUrl &relative) const
{
    QString relPath = relative.path(QUrl::FullyEncoded);
    const QString basePath = m_base.path();
    // A server mounted under a sub-path may already include it in the URL it hands out.
    if (relative.isRelative() && !basePath.isEmpty() && (relPath == basePath || relPath.startsWith(basePath + QLatin1Char('/'))))
        relPath = relPath.mid(basePath.size());
    QUrl u = relative.isRelative() ? endpoint(relPath) : relative;
    // The server may hand out a relative path, or an absolute URL on its own origin (scheme, host and port all equal). Anything
    // else (another host, plain http for an https server, file:, content:, udp:, data: ...) is refused: the player would open it.
    const bool ours = u.scheme().compare(m_base.scheme(), Qt::CaseInsensitive) == 0
        && u.host().compare(m_base.host(), Qt::CaseInsensitive) == 0
        && u.port(m_base.scheme().compare(QLatin1String("https"), Qt::CaseInsensitive) == 0 ? 443 : 80)
            == m_base.port(m_base.scheme().compare(QLatin1String("https"), Qt::CaseInsensitive) == 0 ? 443 : 80);
    if (!ours) return {};
    // keep the original query (if any); add the token
    QUrlQuery q(relative.query());
    if (!m_token.isEmpty() && !q.hasQueryItem("token"))
        q.addQueryItem("token", m_token);
    u.setQuery(q);
    return u;
}

QUrl AbsClient::publicTrackUrl(const QString &sessionId, int trackIndex) const
{
    if (sessionId.isEmpty() || m_base.isEmpty()) return {};
    return endpoint(QStringLiteral("/public/session/%1/track/%2").arg(QString::fromLatin1(QUrl::toPercentEncoding(sessionId))).arg(trackIndex));
}

QUrl AbsClient::withCurrentToken(const QUrl &url) const
{
    if (m_token.isEmpty() || !url.hasQuery()) return url;
    QUrlQuery q(url);
    if (!q.hasQueryItem("token")) return url;
    if (url.host().compare(m_base.host(), Qt::CaseInsensitive) != 0 || url.port(-1) != m_base.port(-1)) return url;
    if (q.queryItemValue("token", QUrl::FullyDecoded) == m_token) return url;
    q.removeAllQueryItems("token");
    q.addQueryItem("token", m_token);
    QUrl u = url;
    u.setQuery(q);
    return u;
}

QString AbsClient::scrub(QString text) const
{
    if (!m_token.isEmpty())
        text.replace(m_token, QStringLiteral("***"));
    return RequestGate::instance().scrub(text);
}

void AbsClient::applyExtraHeaders(QNetworkRequest &req) const
{
    for (const auto &h : m_extraHeaders)
        req.setRawHeader(h.first, h.second);
    RequestGate::instance().apply(req);   // the Cloudflare Access service token (only for the server's host)
}

AbsClient::Headers AbsClient::parseHeaderLines(const QString &text)
{
    Headers out;
    static const QByteArray kTokenChars = QByteArrayLiteral("!#$%&'*+-.^_`|~");
    for (const QString &raw : text.split('\n')) {
        const QString line = raw.trimmed();
        const int c = line.indexOf(':');
        if (c <= 0) continue;
        const QByteArray name = line.left(c).trimmed().toLatin1();
        const QByteArray value = line.mid(c + 1).trimmed().toLatin1();
        bool ok = !name.isEmpty();
        for (char ch : name)
            if (!(std::isalnum(static_cast<unsigned char>(ch)) || kTokenChars.contains(ch))) ok = false;
        if (name.compare("authorization", Qt::CaseInsensitive) == 0 || name.compare("host", Qt::CaseInsensitive) == 0) ok = false;   // ours or the transport's
        if (ok && !value.contains('\r')) out.append({name, value});
    }
    return out;
}

// Estimate of (server clock - device clock) from one answer's Date header. The header is truncated to whole seconds, so the true
// server time is d + [0, 1000) ms, and it was stamped somewhere between the request leaving and the answer arriving. Take the
// middle of both intervals: d + 500 against the midpoint of the round trip. The error is then at most 500 ms + half the round trip
// (the old "header minus now" was off by up to 1000 ms + the whole latency, always in one direction). Of several samples the one with
// the shortest round trip is kept (refreshed every ten minutes so clock drift is followed), and a result within two seconds of
// zero is zero: it is inside what one sample can tell apart from equal clocks, and no real conflict decision turns on it.
void AbsClient::noteServerDate(const QByteArray &date, qint64 sentAtMs)
{
    if (date.isEmpty()) return;
    // "Fri, 18 Dec 2026 22:14:20 GMT": Qt's RFC 2822 parser wants a numeric zone, and HTTP dates are always GMT.
    QDateTime server = QLocale::c().toDateTime(QString::fromLatin1(date).trimmed(), QStringLiteral("ddd, dd MMM yyyy HH:mm:ss 'GMT'"));
    server.setTimeZone(QTimeZone::utc());
    if (!server.isValid()) return;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const qint64 rtt = sentAtMs > 0 && now >= sentAtMs ? now - sentAtMs : 0;
    const qint64 mid = sentAtMs > 0 ? sentAtMs + rtt / 2 : now;
    const qint64 sample = server.toMSecsSinceEpoch() + 500 - mid;
    constexpr qint64 kRefreshMs = 10 * 60 * 1000;
    if (m_haveSkew && rtt > m_skewRttMs && now - m_skewAtMs < kRefreshMs) return;   // a worse sample than the one we hold
    m_skewRttMs = rtt;
    m_skewAtMs = now;
    m_skewMs = qAbs(sample) < 2000 ? 0 : sample;
    m_haveSkew = true;
}

// What went wrong before any HTTP answer arrived, one sentence per cause (a wrong spelling, a closed port and no network need different fixes).
QString AbsClient::connectionProblem(int networkError)
{
    switch (networkError) {
    case QNetworkReply::HostNotFoundError:
        return tr("The server address could not be found. Check the spelling.");
    case QNetworkReply::ConnectionRefusedError:
        return tr("The server refused the connection. Check the port and that Audiobookshelf is running.");
    case QNetworkReply::OperationCanceledError:
    case QNetworkReply::TimeoutError:
        return tr("The server did not answer in time. Check the connection and try again.");
    case QNetworkReply::SslHandshakeFailedError:
        return tr("The server's certificate is not trusted (self-signed or expired?)");
    case QNetworkReply::NetworkSessionFailedError:
    case QNetworkReply::TemporaryNetworkFailureError:
    case QNetworkReply::UnknownNetworkError:
        return tr("No network connection.");
    default:
        return tr("The server cannot be reached. Check the address and your connection.");
    }
}

void AbsClient::send(const QByteArray &verb, const QString &path, const QJsonObject *body, Callback cb, bool auth, bool json, int timeoutMs,
                     const Headers &hdrs, bool retried)
{
    if (RequestGate::instance().blocked() && m_gwHold.isValid() && m_gwHold.elapsed() < m_gwHoldMs && path != QLatin1String("/login")
        && path != QLatin1String("/ping")) {
        QTimer::singleShot(0, this, [cb] {
            Result r;
            r.gateway = true;
            r.error = RequestGate::blockedMessage();
            cb(r);
        });
        return;
    }
    QNetworkRequest req(endpoint(path));
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("oriel"));
    req.setRawHeader("Accept", "application/json");
    req.setTransferTimeout(timeoutMs > 0 ? timeoutMs : m_timeoutMs);
    prepareRedirects(req);
    if (auth && !m_token.isEmpty())
        req.setRawHeader("Authorization", "Bearer " + m_token.toUtf8());
    applyExtraHeaders(req);
    for (const auto &h : hdrs) {
        req.setRawHeader(h.first, h.second);
        // An explicit Cookie (the refresh call) must not be replaced by whatever the in-memory cookie jar holds for this host.
        if (h.first.compare("Cookie", Qt::CaseInsensitive) == 0) req.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    }
    QByteArray payload;
    if (body) {
        req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
        payload = QJsonDocument(*body).toJson(QJsonDocument::Compact);
    }
    const qint64 sentAtMs = QDateTime::currentMSecsSinceEpoch();
    QNetworkReply *reply = verb == "POST"  ? m_nam->post(req, payload)
                         : verb == "GET"   ? m_nam->get(req)
                                           : m_nam->sendCustomRequest(req, verb, payload);
    guardRedirects(reply);
    ++m_inflight;
    const bool hasBody = body != nullptr;
    const QJsonObject bodyCopy = body ? *body : QJsonObject();
    connect(reply, &QNetworkReply::finished, this, [=]() {
        --m_inflight;
        reply->deleteLater();
        noteServerDate(reply->rawHeader("Date"), sentAtMs);
        Result r;
        r.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray data = reply->isOpen() ? reply->readAll() : QByteArray();
        r.refreshCookie = refreshCookieIn(reply->rawHeaderPairs());
        if (reply->error() == QNetworkReply::NoError && !json) {
            r.raw = data;
            r.mime = reply->header(QNetworkRequest::ContentTypeHeader).toString().section(';', 0, 0);
        } else if (reply->error() == QNetworkReply::NoError) {
            QJsonParseError pe;
            r.doc = QJsonDocument::fromJson(data, &pe);
            // ABS answers some POSTs (sync/close) with plain "OK"; only complain if JSON was required
            if (pe.error != QJsonParseError::NoError && !data.isEmpty() && data.trimmed() != "OK")
                r.error = tr("The server sent a reply Oriel does not understand. Check that the address is an Audiobookshelf server.");
        } else if (RequestGate::instance().inspect(reply)) {
            // The gateway in front of the server refused us (docs/remote-access.md): not an Audiobookshelf sign-out, and a token
            // refresh would hit the same wall. Callers treat it like an unreachable server.
            r.gateway = true;
            r.error = RequestGate::blockedMessage();
            m_gwHoldMs = m_gwHoldMs ? std::min(m_gwHoldMs * 2, 300000) : 10000;
            m_gwHold.restart();
        } else {
            if (m_gwHoldMs) { m_gwHoldMs = 0; m_gwHold.invalidate(); }
            r.authFailed = r.status == 401 || r.status == 403;
            if (r.authFailed) {
                const RequestGate &g = RequestGate::instance();
                const bool viaGateway = g.gatewayMode() && reply->url().host().toLower() == g.gatewayHost();
                r.fromAbs = isAbsAuthFailure(r.status, reply->rawHeaderPairs(), data, viaGateway);
                qInfo("auth: %s %s answered %d (%s%s)", verb.constData(), qPrintable(path.section(QLatin1Char('?'), 0, 0)), r.status,
                      r.fromAbs ? "Audiobookshelf" : "not recognisably Audiobookshelf", viaGateway ? ", through the gateway" : "");
            }
            QString text = QString::fromUtf8(data.left(200)).trimmed();
            if (text.startsWith('<') || text.startsWith('{'))
                text.clear();   // html error pages / json blobs are not user-facing
            if (text.isEmpty())
                text = r.status ? tr("The server answered with an error (HTTP %1). Try again in a moment.").arg(r.status) : connectionProblem(reply->error());
            r.error = scrub(text);
        }
        // An expired access token: refresh once, then repeat this request with the new one.
        if (r.status == 401 && !r.gateway && auth && !retried && m_refreshToken.isEmpty())
            qInfo("auth: the access token was refused and no refresh token is held, so it cannot be renewed");
        if (r.status == 401 && !r.gateway && auth && !retried && !m_refreshToken.isEmpty()) {
            refreshAccess([=](bool ok) {
                if (ok) {
                    send(verb, path, hasBody ? &bodyCopy : nullptr, cb, auth, json, timeoutMs, hdrs, true);
                } else if (m_refreshRefused) {
                    cb(r);   // the refresh token itself was refused: the sign-out is real
                } else {
                    // The refresh could not be completed (timeout, 5xx, 429, network drop): that says nothing about the credentials.
                    Result f = r;
                    f.authFailed = false;
                    f.error = QStringLiteral("Could not refresh the session (server unreachable or busy)");
                    cb(f);
                }
            });
            return;
        }
        cb(r);
    });
}

// POST /auth/refresh with the refresh token in `x-refresh-token`. One call serves every request waiting for a new token.
void AbsClient::refreshAccess(std::function<void(bool)> done)
{
    m_refreshWaiters.append(done);
    if (m_refreshing) return;
    m_refreshing = true;
    const QString used = m_refreshToken;
    const int gen = m_authGen;
    qInfo("auth: refreshing the access token");
    // The token goes both ways Audiobookshelf reads it: the x-refresh-token header (direct connections) and the refresh_token cookie
    // (the Oriel gateway forwards Cookie but drops unknown headers such as x-refresh-token).
    const Headers hdrs{{"x-refresh-token", used.toUtf8()}, {"Cookie", "refresh_token=" + used.toUtf8()}};
    send("POST", "/auth/refresh", nullptr, [this, used, gen](const Result &r) {
        m_refreshing = false;
        if (gen != m_authGen) {   // signed out (or in again) while the call was out: this answer belongs to a dead session
            qInfo("auth: a refresh answered after the credentials were dropped: ignored");
            m_refreshRefused = false;
            const auto stale = m_refreshWaiters;
            m_refreshWaiters.clear();
            for (const auto &w : stale) w(false);
            return;
        }
        m_refreshRefused = r.authFailed;
        const QJsonObject user = r.doc.object().value("user").toObject();
        QString access = user.value("accessToken").toString();
        if (access.isEmpty()) access = user.value("token").toString();
        const bool ok = r.error.isEmpty() && !access.isEmpty();
        if (ok) {
            m_token = access;
            // A rotated refresh token: in the body when the header reached the server, else only in the Set-Cookie.
            QString rt = user.value("refreshToken").toString();
            const char *src = "body";
            if (rt.isEmpty()) { rt = r.refreshCookie; src = "cookie"; }
            if (rt.isEmpty()) src = "none, the old one stays";
            if (!rt.isEmpty()) m_refreshToken = rt;
            qInfo("auth: refresh ok (new refresh token: %s)", src);
            emit tokenRefreshed(m_token, m_refreshToken);
        } else if (r.authFailed && r.fromAbs && m_refreshToken == used) {   // a proxy's 401 says nothing about the refresh token
            qInfo("auth: refresh refused (HTTP %d): the refresh token is no longer valid", r.status);
            m_refreshToken.clear();   // revoked or expired for good: do not keep retrying
        } else {
            qInfo("auth: refresh could not complete (HTTP %d%s), keeping the refresh token", r.status, r.gateway ? ", gateway refused" : "");
        }
        const auto waiters = m_refreshWaiters;
        m_refreshWaiters.clear();
        for (const auto &w : waiters) w(ok);
    }, false, true, 0, hdrs, true);
}

void AbsClient::serverLogout()
{
    if (m_refreshToken.isEmpty() || m_base.isEmpty()) return;
    const QByteArray rt = m_refreshToken.toUtf8();
    const Headers hdrs{{"x-refresh-token", rt}, {"Cookie", "refresh_token=" + rt}};
    const QJsonObject body{{"refreshToken", m_refreshToken}};
    // `retried` set: a 401 here must not start a refresh. The answer is not needed; the sign-out does not wait for it.
    send("POST", "/logout", &body, [](const Result &) {}, true, false, 10000, hdrs, true);
}

void AbsClient::clearCookies()
{
    QNetworkCookieJar *jar = m_nam->cookieJar();
    if (!jar) return;
    for (const QNetworkCookie &c : jar->cookiesForUrl(m_base)) jar->deleteCookie(c);
}

void AbsClient::flushPending(int timeoutMs)
{
    QElapsedTimer t;
    t.start();
    QEventLoop loop;
    while (m_inflight > 0 && t.elapsed() < timeoutMs)
        loop.processEvents(QEventLoop::AllEvents, 50);
}

bool AbsClient::isAbsAuthFailure(int status, const QList<QPair<QByteArray, QByteArray>> &headers, const QByteArray &body, bool /*throughGateway*/)
{
    if (status != 401 && status != 403) return false;
    bool challenge = false;
    for (const auto &h : headers) {
        const QByteArray n = h.first.toLower();
        if (n == "x-powered-by" && h.second.contains("Express")) return true;
        if (n == "www-authenticate") challenge = true;
    }
    // Through the Worker the header test above never fires (it strips X-Powered-By); a 403, or a 401 with any other body, may be Cloudflare's.
    return status == 401 && !challenge && body.trimmed() == "Unauthorized";
}

QString AbsClient::refreshCookieIn(const QList<QPair<QByteArray, QByteArray>> &headers)
{
    for (const auto &h : headers) {
        if (h.first.compare("Set-Cookie", Qt::CaseInsensitive) != 0) continue;
        for (const QNetworkCookie &c : QNetworkCookie::parseCookies(h.second))   // Qt joins repeated Set-Cookie headers with '\n'
            if (c.name() == "refresh_token" && !c.value().isEmpty()) return QString::fromUtf8(c.value());
    }
    return {};
}

// The server answered that this request can never succeed (item gone, payload refused): a retry only repeats it.
bool AbsClient::definiteRefusal(const Result &r)
{
    return r.status >= 400 && r.status < 500 && !r.authFailed && r.status != 408 && r.status != 429;
}

void AbsClient::failOp(const QString &op, const Result &r)
{
    m_lastAuthFromAbs = r.authFailed && r.fromAbs;
    m_lastAuthStatus = r.authFailed ? r.status : 0;
    emit requestFailed(op, r.error, r.authFailed);
}

void AbsClient::login(const QString &username, const QString &password)
{
    QJsonObject body{{"username", username}, {"password", password}};
    send("POST", "/login", &body, [this, username](const Result &r) {
        if (!r.error.isEmpty()) {
            // A 404, or a 200 that is not Audiobookshelf's JSON, means the address is not an Audiobookshelf server at all.
            const bool notAbs = r.status == 404 || r.status == 405 || (r.status == 200 && !r.gateway);
            emit loginFailed(r.authFailed ? tr("Wrong username or password") : notAbs ? tr("No Audiobookshelf server answered at this address.") : r.error);
            return;
        }
        const QJsonObject user = r.doc.object().value("user").toObject();
        // Audiobookshelf 2.26+: with `x-return-tokens` the reply carries a short-lived accessToken and a refreshToken;
        // older servers (and the legacy token) only have `token`.
        QString token = user.value("accessToken").toString();
        if (token.isEmpty()) token = user.value("token").toString();
        m_refreshToken = user.value("refreshToken").toString();
        // Behind the Oriel gateway x-return-tokens does not reach the server, which then sets the refresh token as a cookie only.
        const bool fromCookie = m_refreshToken.isEmpty() && !r.refreshCookie.isEmpty();
        if (fromCookie) m_refreshToken = r.refreshCookie;
        qInfo("auth: signed in (access token: %s, refresh token: %s)", user.contains("accessToken") ? "short-lived" : "legacy",
              m_refreshToken.isEmpty() ? "none" : fromCookie ? "from the cookie" : "from the body");
        if (token.isEmpty()) {
            emit loginFailed(tr("The server did not accept the sign-in. Try again."));
            return;
        }
        m_token = token;
        m_progress = parse::mediaProgress(user.value("mediaProgress").toArray());
        setBookmarks(parse::bookmarks(user.value("bookmarks").toArray()));
        emit loginSucceeded(token, user.value("username").toString(username));
    }, false, true, 0, {{"x-return-tokens", "true"}});
}

void AbsClient::ping()
{
    send("GET", "/ping", nullptr, [this](const Result &r) {
        const bool ok = r.error.isEmpty() && r.doc.object().value("success").toBool();
        emit pingFinished(ok, ok ? QString() : (r.error.isEmpty() ? tr("No Audiobookshelf server answered at this address.") : r.error));
    }, false);
}

void AbsClient::fetchLibraries()
{
    send("GET", "/api/libraries", nullptr, [this](const Result &r) {
        if (!r.error.isEmpty())
            return failOp("libraries", r);
        emit librariesReady(parse::libraries(r.doc.object()));
    });
}

void AbsClient::fetchMe()
{
    send("GET", "/api/me", nullptr, [this](const Result &r) {
        if (!r.error.isEmpty())
            return failOp("me", r);
        m_progress = parse::mediaProgress(r.doc.object().value("mediaProgress").toArray());
        setBookmarks(parse::bookmarks(r.doc.object().value("bookmarks").toArray()));
        emit progressReady(m_progress);
    });
}

void AbsClient::pullProgress()
{
    send("GET", "/api/me", nullptr, [this](const Result &r) {
        if (!r.error.isEmpty())
            return failOp("pull", r);
        m_progress = parse::mediaProgress(r.doc.object().value("mediaProgress").toArray());
        setBookmarks(parse::bookmarks(r.doc.object().value("bookmarks").toArray()));
        emit progressPulled(m_progress);
    });
}

void AbsClient::noteRemoteProgress(const QString &bookId, const BookProgress &bp)
{
    if (bookId.isEmpty()) return;
    BookProgress &c = m_progress[bookId];
    const QString keepId = bp.id.isEmpty() ? c.id : bp.id;
    c = bp;
    c.id = keepId;
}

void AbsClient::fetchItems(const QString &libraryId)
{
    send("GET", "/api/me", nullptr, [this, libraryId](const Result &me) {
        if (!me.error.isEmpty())
            return failOp("items", me);
        m_progress = parse::mediaProgress(me.doc.object().value("mediaProgress").toArray());
        setBookmarks(parse::bookmarks(me.doc.object().value("bookmarks").toArray()));
        emit progressReady(m_progress);
        const QString path = QStringLiteral("/api/libraries/%1/items?limit=0&minified=1&sort=media.metadata.title").arg(libraryId);
        send("GET", path, nullptr, [this, libraryId](const Result &r) {
            if (!r.error.isEmpty())
                return failOp("items", r);
            QVector<BookSummary> out;
            for (const auto &v : r.doc.object().value("results").toArray()) {
                const QJsonObject item = v.toObject();
                if (item.value("mediaType").toString() != "book")
                    continue;
                BookSummary b = parse::bookSummary(item);
                b.coverUrl = coverUrl(b.bookId);
                const auto it = m_progress.constFind(b.bookId);
                if (it != m_progress.constEnd()) {
                    b.ebookProgress = it->ebookProgress;
                    b.ebookLocation = it->ebookLocation;
                    b.progress = b.hasAudio ? it->progress : it->ebookProgress;   // ebook-only items track only reading progress
                    b.isFinished = it->isFinished;
                    b.lastUpdate = it->lastUpdate;
                }
                out.push_back(b);
            }
            emit itemsReady(libraryId, out);
        });
    });
}

void AbsClient::setBookmarks(const QVector<Bookmark> &all)
{
    m_bookmarks.clear();
    for (const Bookmark &b : all)
        m_bookmarks[b.bookId].push_back(b);
}

void AbsClient::fetchBookmarks(const QString &bookId)
{
    send("GET", "/api/me", nullptr, [this, bookId](const Result &r) {
        if (!r.error.isEmpty())
            return failOp("bookmarks", r);
        m_progress = parse::mediaProgress(r.doc.object().value("mediaProgress").toArray());
        setBookmarks(parse::bookmarks(r.doc.object().value("bookmarks").toArray()));
        emit bookmarksReady(bookId, m_bookmarks.value(bookId));
    });
}

// Whole seconds: the server compares the time for equality when it patches or deletes.
static qint64 bookmarkKey(double timeSec) { return qint64(std::floor(std::max(0.0, timeSec))); }

void AbsClient::bookmarkWrite(const QByteArray &verb, const QString &bookId, double key, const QString &title)
{
    QJsonObject body{{"time", key}, {"title", title}};
    const bool del = verb == "DELETE";
    const QString suffix = del ? QStringLiteral("/%1").arg(qint64(key)) : QString();
    send(verb, QStringLiteral("/api/me/item/%1/bookmark%2").arg(bookId, suffix), del ? nullptr : &body,
         [this, del, bookId, key](const Result &r) {
        if (!r.error.isEmpty())
            return failOp("bookmarks", r);
        QVector<Bookmark> &list = m_bookmarks[bookId];
        list.erase(std::remove_if(list.begin(), list.end(), [&](const Bookmark &b) { return b.timeSec == key; }), list.end());
        if (!del) {
            Bookmark nb = parse::bookmark(r.doc.object());
            nb.bookId = bookId;
            nb.timeSec = key;
            list.push_back(nb);
            std::sort(list.begin(), list.end(), [](const Bookmark &x, const Bookmark &y) { return x.timeSec < y.timeSec; });
        }
        emit bookmarksReady(bookId, list);
    });
}

void AbsClient::createBookmark(const QString &bookId, double timeSec, const QString &title)
{
    bookmarkWrite("POST", bookId, double(bookmarkKey(timeSec)), title);
}

void AbsClient::renameBookmark(const QString &bookId, double timeSec, const QString &title)
{
    bookmarkWrite("PATCH", bookId, double(bookmarkKey(timeSec)), title);
}

void AbsClient::deleteBookmark(const QString &bookId, double timeSec)
{
    bookmarkWrite("DELETE", bookId, double(bookmarkKey(timeSec)), {});
}

void AbsClient::resetProgress(const QString &bookId)
{
    const auto it = m_progress.constFind(bookId);
    if (it == m_progress.constEnd() || it->id.isEmpty())
        return emit requestFailed("progress", QStringLiteral("No saved progress for this book"), false);
    send("DELETE", QStringLiteral("/api/me/progress/%1").arg(it->id), nullptr, [this, bookId](const Result &r) {
        if (!r.error.isEmpty())
            return failOp("progress", r);
        m_progress.remove(bookId);
        emit progressReady(m_progress);
        emit progressReset(bookId);
    });
}

void AbsClient::readProgress(BookProgress &bp, const QJsonObject &o)
{
    bp.ebookLocation = o.value("ebookLocation").toString();
    bp.ebookProgress = std::clamp(o.value("ebookProgress").toDouble(), 0.0, 1.0);
    bp.isFinished = o.value("isFinished").toBool();
    bp.id = o.value("id").toString();
    bp.currentSec = o.value("currentTime").toDouble();
    bp.lastUpdate = static_cast<qint64>(o.value("lastUpdate").toDouble());
}

void AbsClient::fetchEbook(const QString &bookId)
{
    // The saved position first, so another device's progress wins over what was cached at login. 404 = never opened: fine.
    send("GET", QStringLiteral("/api/me/progress/%1").arg(bookId), nullptr, [this, bookId](const Result &p) {
        if (p.error.isEmpty())
            readProgress(m_progress[bookId], p.doc.object());
        send("GET", QStringLiteral("/api/items/%1/ebook").arg(bookId), nullptr, [this, bookId](const Result &r) {
            if (!r.error.isEmpty()) {
                if (r.status != 404)
                    return failOp("ebook", r);
                Result f = r;   // a 404 is the server saying it has no file for this item: say that instead of its bare reply
                f.error = tr("the server has no ebook file for this title. Check the item in Audiobookshelf (a library scan may be needed).");
                return failOp("ebook", f);
            }
            emit ebookReady(bookId, r.raw);
        }, true, false);
    });
}

void AbsClient::fetchEbookPosition(const QString &bookId, int timeoutMs)
{
    send("GET", QStringLiteral("/api/me/progress/%1").arg(bookId), nullptr, [this, bookId](const Result &p) {
        if (p.error.isEmpty())
            readProgress(m_progress[bookId], p.doc.object());
        emit ebookPositionFetched(bookId, p.error.isEmpty() || p.status == 404);   // 404: never opened, the server answered
    }, true, true, timeoutMs);
}

void AbsClient::patchEbookProgress(const QString &bookId, const QString &location, double fraction, int finished)
{
    QJsonObject body{{"ebookLocation", location}, {"ebookProgress", fraction}};
    if (finished >= 0)
        body.insert("isFinished", finished > 0);
    send("PATCH", QStringLiteral("/api/me/progress/%1").arg(bookId), &body, [this, bookId, location](const Result &r) {
        if (!r.error.isEmpty()) {
            emit ebookProgressFailed(bookId, location);
            if (definiteRefusal(r)) emit ebookProgressRefused(bookId, location);
            return failOp("progress", r);
        }
        emit ebookProgressSaved(bookId);
        emit ebookProgressDelivered(bookId, location);
    });
}

void AbsClient::saveEbookProgress(const QString &bookId, const QString &location, double fraction, int finished)
{
    fraction = std::clamp(fraction, 0.0, 1.0);
    emit ebookBaseline(bookId, m_progress.value(bookId).ebookLocation);   // what the server last told us, before we overwrite it
    BookProgress &p = m_progress[bookId];          // keep the cache current so a re-open starts where we left off
    p.ebookLocation = location;
    p.ebookProgress = fraction;
    if (finished >= 0)
        p.isFinished = finished > 0;
    patchEbookProgress(bookId, location, fraction, finished);
}

void AbsClient::syncEbookProgress(const QString &bookId, const QString &location, double fraction, int finished, qint64 localTimeMs)
{
    EbookPosition p;
    p.id = bookId; p.cfi = location; p.fraction = fraction; p.finished = finished; p.savedAt = localTimeMs;
    syncEbookProgress(p);   // no baseline known: decided by time, corrected for the clock skew
}

void AbsClient::syncEbookProgress(const EbookPosition &local)
{
    const QString bookId = local.id, location = local.cfi;
    const double fraction = std::clamp(local.fraction, 0.0, 1.0);
    const int finished = local.finished;
    send("GET", QStringLiteral("/api/me/progress/%1").arg(bookId), nullptr, [=](const Result &p) {
        if (!p.error.isEmpty() && p.status != 404) {
            emit ebookProgressFailed(bookId, location);
            return;
        }
        if (p.error.isEmpty()) {
            BookProgress remote;
            readProgress(remote, p.doc.object());
            const auto d = EbookPendingStore::decide(local, remote.ebookLocation, remote.lastUpdate, m_skewMs);
            if (d == EbookPendingStore::Decision::UseServer) {   // read on elsewhere, and later than us: that wins
                BookProgress &bp = m_progress[bookId];
                bp.ebookLocation = remote.ebookLocation;
                bp.ebookProgress = remote.ebookProgress;
                bp.lastUpdate = remote.lastUpdate;
                emit ebookPositionSuperseded(bookId);
                return;
            }
            if (d == EbookPendingStore::Decision::AlreadyEqual) {   // nothing to say, and no write that would bump lastUpdate
                emit ebookProgressDelivered(bookId, location);
                return;
            }
        }
        BookProgress &bp = m_progress[bookId];
        bp.ebookLocation = location;
        bp.ebookProgress = fraction;
        if (finished >= 0)
            bp.isFinished = finished > 0;
        patchEbookProgress(bookId, location, fraction, finished);
    });
}

void AbsClient::patchFinished(const QString &itemId, bool finished, double positionSec, double durationSec, double ebookFraction)
{
    QJsonObject body{{"isFinished", finished}};
    if (positionSec >= 0) {
        body.insert("currentTime", positionSec);
        body.insert("progress", durationSec > 0 ? std::clamp(positionSec / durationSec, 0.0, 1.0) : (finished ? 1.0 : 0.0));
        if (durationSec > 0) body.insert("duration", durationSec);
    }
    if (ebookFraction >= 0) body.insert("ebookProgress", std::clamp(ebookFraction, 0.0, 1.0));
    send("PATCH", QStringLiteral("/api/me/progress/%1").arg(itemId), &body, [this, itemId, finished](const Result &r) {
        if (!r.error.isEmpty()) {
            const bool retry = !(r.status >= 400 && r.status < 500 && r.status != 401 && r.status != 408 && r.status != 429);
            emit finishedFailed(itemId, retry);
            return;
        }
        BookProgress &p = m_progress[itemId];     // keep the cache current: a re-open or a library refresh reads it
        p.isFinished = finished;
        emit finishedDelivered(itemId, finished);
    });
}

void AbsClient::fetchProgressFor(const QString &bookId, int timeoutMs)
{
    send("GET", QStringLiteral("/api/me/progress/%1").arg(bookId), nullptr, [this, bookId](const Result &r) {
        BookProgress bp;
        if (r.error.isEmpty()) {
            readProgress(bp, r.doc.object());
            bp.progress = std::clamp(r.doc.object().value("progress").toDouble(), 0.0, 1.0);
        }
        emit progressFetched(bookId, r.error.isEmpty() ? 200 : (r.status == 0 ? 0 : r.status), bp);
    }, true, true, timeoutMs);
}

void AbsClient::uploadAudioPosition(const AudioUpload &u)
{
    const double dur = std::max(0.0, u.durationSec);
    const double pos = dur > 0 ? std::clamp(u.positionSec, 0.0, dur) : std::max(0.0, u.positionSec);
    auto patch = [this, u, pos, dur]() {
        if (!u.patchPosition) return emit audioPositionUploaded(u.bookId, pos, u.listenedSec);
        // `progress` must be sent: the server does not derive it from currentTime (verified live 2026-12-18).
        QJsonObject body{{"currentTime", pos}, {"progress", dur > 0 ? pos / dur : 0.0}};
        if (dur > 0) body.insert("duration", dur);
        send("PATCH", QStringLiteral("/api/me/progress/%1").arg(u.bookId), &body, [this, u, pos](const Result &r) {
            if (!r.error.isEmpty()) {
                emit audioPositionFailed(u.bookId, r.authFailed);
                if (definiteRefusal(r)) emit audioPositionRefused(u.bookId);
                return failOp("progress", r);
            }
            auto it = m_progress.find(u.bookId);
            if (it != m_progress.end()) it->currentSec = pos;
            emit audioPositionUploaded(u.bookId, pos, u.listenedSec);
        });
    };
    if (u.listenedSec <= 0 || u.sessionId.isEmpty()) return patch();
    // The offline session, as the official apps deliver it. Its id is ours, the server stores the cumulative
    // timeListening per id, so a retry never counts twice. It also moves the progress row (lastUpdate comes out
    // hours off on this server: verified live), hence the PATCH after it.
    const qint64 now = QDateTime::currentMSecsSinceEpoch() + m_skewMs;
    const QJsonObject device = deviceInfo();
    QJsonObject body{{"id", u.sessionId}, {"libraryItemId", u.bookId}, {"mediaType", QStringLiteral("book")},
                     {"duration", dur}, {"currentTime", pos}, {"timeListening", u.listenedSec},
                     {"startedAt", double(u.startedAtMs ? u.startedAtMs + m_skewMs : now)}, {"updatedAt", double(now)},
                     {"startTime", u.startSec}, {"displayTitle", u.title.isEmpty() ? QStringLiteral("Audiobook") : u.title},
                     {"displayAuthor", u.author}, {"playMethod", 3}, {"mediaPlayer", QStringLiteral("oriel")}, {"deviceInfo", device}};
    send("POST", QStringLiteral("/api/session/local"), &body, [this, u, patch](const Result &r) {
        if (!r.error.isEmpty()) {
            emit audioPositionFailed(u.bookId, r.authFailed);
            if (definiteRefusal(r)) emit audioPositionRefused(u.bookId);
            return failOp("sync", r);
        }
        patch();
    });
}

void AbsClient::fetchCover(const QString &bookId, int width)
{
    QString path = QStringLiteral("/api/items/%1/cover").arg(bookId);
    if (width > 0)
        path += QStringLiteral("?width=%1").arg(width);
    send("GET", path, nullptr, [this, bookId, width](const Result &r) {
        if (!r.error.isEmpty()) {
            emit coverFailed(bookId, width, r.status == 404);
            return failOp("cover", r);
        }
        emit coverFetched(bookId, width, r.raw, r.mime);
    }, true, false);
}

void AbsClient::fetchItemDetail(const QString &bookId)
{
    send("GET", QStringLiteral("/api/items/%1?expanded=1").arg(bookId), nullptr, [this](const Result &r) {
        if (!r.error.isEmpty())
            return failOp("item", r);
        BookDetail d = parse::itemDetail(r.doc.object());
        d.summary.coverUrl = coverUrl(d.summary.bookId);
        for (auto &t : d.tracks)
            t.url = resolveMediaUrl(t.url);
        d.tracks.erase(std::remove_if(d.tracks.begin(), d.tracks.end(), [](const AudioTrack &t) { return t.url.isEmpty(); }), d.tracks.end());
        if (const auto it = m_progress.constFind(d.summary.bookId); it != m_progress.constEnd()) {
            d.summary.progress = it->progress;
            d.summary.isFinished = it->isFinished;
        }
        emit itemDetailReady(d);
    });
}

QJsonObject AbsClient::deviceInfo() const
{
    return QJsonObject{{"deviceId", m_deviceId}, {"clientName", QStringLiteral("oriel")}, {"deviceName", m_deviceName},
                       {"clientVersion", m_clientVersion}};
}

QJsonObject AbsClient::playBody() const
{
    const QJsonObject device = deviceInfo();
    return QJsonObject{{"deviceInfo", device},
                       {"forceDirectPlay", true},
                       {"forceTranscode", false},
                       {"mediaPlayer", QStringLiteral("oriel")},
                       {"supportedMimeTypes",
                        QJsonArray{"audio/flac", "audio/mpeg", "audio/mp4", "audio/m4b", "audio/x-m4b", "audio/ogg",
                                   "audio/opus", "audio/aac", "audio/x-aac", "audio/wav", "audio/x-ms-wma", "audio/webm"}}};
}

void AbsClient::startSession(const QString &bookId) { startSessionWithin(bookId, 0); }

void AbsClient::startSessionWithin(const QString &bookId, int timeoutMs)
{
    QJsonObject body = playBody();
    send("POST", QStringLiteral("/api/items/%1/play").arg(bookId), &body, [this, bookId](const Result &r) {
        if (!r.error.isEmpty())
            return emit sessionFailed(bookId, r.error);
        PlaybackSession s = parse::playbackSession(r.doc.object());
        if (s.sessionId.isEmpty() || s.tracks.isEmpty())
            return emit sessionFailed(bookId, QStringLiteral("Server returned no playable audio"));
        if (s.bookId.isEmpty())
            s.bookId = bookId;
        s.coverUrl = coverUrl(s.bookId);
        for (auto &t : s.tracks) {
            t.url = resolveMediaUrl(t.url);
            if (!t.url.isEmpty()) t.publicUrl = publicTrackUrl(s.sessionId, t.index);
        }
        s.tracks.erase(std::remove_if(s.tracks.begin(), s.tracks.end(), [](const AudioTrack &t) { return t.url.isEmpty(); }), s.tracks.end());
        if (s.tracks.isEmpty())
            return emit sessionFailed(bookId, QStringLiteral("Server returned no playable audio"));
        m_sessionDuration.insert(s.sessionId, s.durationSec);
        m_sessionBook.insert(s.sessionId, s.bookId);
        m_ownSessionIds.insert(s.sessionId);
        emit sessionStarted(s);
    }, true, true, timeoutMs);
}

QJsonObject AbsClient::syncBody(double currentSec, double listenedSec, double durationSec)
{
    QJsonObject o{{"currentTime", std::max(0.0, currentSec)}, {"timeListened", std::max(0.0, listenedSec)}};
    if (durationSec > 0)
        o.insert("duration", durationSec);
    return o;
}

// The server forgets a session after a while (404). The player keeps its old id: the client opens a new session for the
// same book, remembers the pair, and repeats the request, so nothing needs the user. Listened time is carried over.
void AbsClient::reopenAndRetry(const QString &playerId, bool close, double currentSec, double listenedSec)
{
    const QString book = m_sessionBook.value(playerId);
    if (book.isEmpty() || m_reopening.contains(playerId)) {   // unknown book, or a reopen is already under way: keep the time
        m_unsentListened[playerId] += listenedSec;
        emit sessionSyncFailed(playerId, false);
        emit requestFailed(close ? "close" : "sync", QStringLiteral("The server no longer has this session"), false);
        return;
    }
    m_reopening.insert(playerId);
    QJsonObject body = playBody();
    send("POST", QStringLiteral("/api/items/%1/play").arg(book), &body, [=](const Result &r) {
        m_reopening.remove(playerId);
        const PlaybackSession s = r.error.isEmpty() ? parse::playbackSession(r.doc.object()) : PlaybackSession();
        if (s.sessionId.isEmpty()) {
            m_unsentListened[playerId] += listenedSec;
            emit sessionSyncFailed(playerId, r.authFailed);
            return failOp(close ? "close" : "sync", r);
        }
        m_alias.insert(playerId, s.sessionId);
        m_ownSessionIds.insert(s.sessionId);
        m_sessionDuration.insert(s.sessionId, m_sessionDuration.value(playerId, s.durationSec));
        emit sessionReopened(playerId, s.sessionId);
        if (close) doClose(playerId, currentSec, listenedSec, false);
        else doSync(playerId, currentSec, listenedSec, false);
    });
}

void AbsClient::syncSession(const QString &playerId, double currentSec, double listenedSec)
{
    // Listened time that a failed sync could not deliver is carried into the next one.
    doSync(playerId, currentSec, listenedSec + m_unsentListened.take(playerId), true);
}

void AbsClient::closeSession(const QString &playerId, double currentSec, double listenedSec)
{
    doClose(playerId, currentSec, listenedSec + m_unsentListened.take(playerId), true);
}

void AbsClient::doSync(const QString &playerId, double currentSec, double listenedSec, bool allowReopen)
{
    const QString sessionId = liveSession(playerId);
    QJsonObject body = syncBody(currentSec, listenedSec, m_sessionDuration.value(sessionId));
    send("POST", QStringLiteral("/api/session/%1/sync").arg(sessionId), &body, [=](const Result &r) {
        if (r.status == 404 && allowReopen && !m_reopening.contains(playerId))
            return reopenAndRetry(playerId, false, currentSec, listenedSec);
        if (!r.error.isEmpty()) {
            m_unsentListened[playerId] += listenedSec;
            emit sessionSyncFailed(playerId, r.authFailed);
            return failOp("sync", r);
        }
        emit sessionSynced(playerId, currentSec);
    });
}

void AbsClient::doClose(const QString &playerId, double currentSec, double listenedSec, bool allowReopen)
{
    const QString sessionId = liveSession(playerId);
    QJsonObject body = syncBody(currentSec, listenedSec, m_sessionDuration.value(sessionId));
    send("POST", QStringLiteral("/api/session/%1/close").arg(sessionId), &body, [=](const Result &r) {
        if (r.status == 404 && allowReopen && !m_reopening.contains(playerId))
            return reopenAndRetry(playerId, true, currentSec, listenedSec);   // the final position and time still have to land
        if (!r.error.isEmpty()) {
            m_unsentListened[playerId] += listenedSec;
            emit sessionSyncFailed(playerId, r.authFailed);
            return failOp("close", r);
        }
        m_sessionDuration.remove(sessionId); m_sessionBook.remove(playerId); m_alias.remove(playerId);
        emit sessionClosed(playerId, currentSec);
    });
}

} // namespace abp
