// SPDX-License-Identifier: MIT
#include "request_gate.h"
#include "safe_redirect.h"
#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutexLocker>
#include <QRegularExpression>
#include <QUrlQuery>

namespace abp {

const char *RequestGate::kBlockedMessage = "Remote access token rejected or missing";
const char *RequestGate::kGatewayUnpairedMessage = "This server needs the owner's approval before you can sign in.";
const char *RequestGate::kSessionHeader = "X-Oriel-Session";
const char *RequestGate::kSessionParam = "oriel_session";

static bool printableAscii(const QString &s)
{
    for (QChar c : s)
        if (c.unicode() < 0x21 || c.unicode() > 0x7e) return false;   // no spaces, controls, CR/LF (header injection) or non-ASCII
    return !s.isEmpty();
}

CfAccess CfAccess::parse(const QString &text, const QString &secretIn, QString *error)
{
    auto fail = [&](const QString &why) { if (error) *error = why; return CfAccess(); };
    QString id = text.trimmed(), secret = secretIn.trimmed();
    if (secret.isEmpty()) {
        static const QString kScheme = QStringLiteral("oriel-access://");
        if (id.startsWith(kScheme, Qt::CaseInsensitive)) {
            QByteArray b = id.mid(kScheme.size()).trimmed().toLatin1();
            while (b.endsWith('/')) b.chop(1);
            QByteArray raw = QByteArray::fromBase64(b, QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals | QByteArray::IgnoreBase64DecodingErrors);
            if (raw.isEmpty() || raw.contains('\0')) raw = QByteArray::fromBase64(b, QByteArray::Base64Encoding | QByteArray::IgnoreBase64DecodingErrors);
            const QJsonObject o = QJsonDocument::fromJson(raw).object();
            if (!o.isEmpty()) {
                id = o.value(QStringLiteral("id")).toString().trimmed();
                secret = o.value(QStringLiteral("secret")).toString().trimmed();
            } else {
                id = QString::fromUtf8(raw).trimmed();
            }
        }
        if (secret.isEmpty()) {
            const int c = id.indexOf(QLatin1Char(':'));
            if (c <= 0 || c == id.size() - 1) return fail(QObject::tr("Enter the Client ID and the Client Secret, or paste id:secret."));
            secret = id.mid(c + 1).trimmed();
            id = id.left(c).trimmed();
        }
    }
    if (id.isEmpty() || secret.isEmpty()) return fail(QObject::tr("Enter the Client ID and the Client Secret."));
    if (!printableAscii(id) || !printableAscii(secret)) return fail(QObject::tr("The Client ID and Secret must be plain text without spaces."));
    return {id, secret};
}

QString CfAccess::share(const CfAccess &a)
{
    return QStringLiteral("oriel-access://") + QString::fromLatin1(a.joined().toUtf8().toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

RequestGate &RequestGate::instance()
{
    static RequestGate g;
    return g;
}

void RequestGate::resetForTest()
{
    {
        QMutexLocker l(&m_mu);
        m_access = {};
        m_accessHost.clear();
        m_serverHost.clear();
        m_extraHost.clear();
        m_gatewayHost.clear();
        m_serverPin = m_extraPin = m_gatewayPin = {};
        m_gwSession.clear();
        m_gwExpires = 0;
    }
    setBlocked(false);
}

void RequestGate::setAccess(const CfAccess &a, const QString &host)
{
    {
        QMutexLocker l(&m_mu);
        m_access = a;
        m_accessHost = a.valid() ? host.toLower() : QString();
    }
    setBlocked(false);
    emit accessChanged();
}

QString RequestGate::accessHost() const { QMutexLocker l(&m_mu); return m_accessHost; }
CfAccess RequestGate::access() const { QMutexLocker l(&m_mu); return m_access; }
bool RequestGate::hasAccess() const { QMutexLocker l(&m_mu); return m_access.valid(); }

void RequestGate::setServerHost(const QString &host, const QString &scheme, int port)
{
    QMutexLocker l(&m_mu);
    m_serverHost = host.toLower();
    m_serverPin = {scheme.toLower(), port};
}
void RequestGate::setExtraHost(const QString &host, const QString &scheme, int port)
{
    QMutexLocker l(&m_mu);
    m_extraHost = host.toLower();
    m_extraPin = {scheme.toLower(), port};
}

// True when `url` is the pinned origin. No pin: only the scheme must be http(s). An http origin may be upgraded to https on its port.
bool RequestGate::pinOk(const OriginPin &pin, const QUrl &url)
{
    QString us = url.scheme().toLower();
    if (us == QLatin1String("ws")) us = QStringLiteral("http");          // the realtime handshake: same origin rules as the page it upgrades
    else if (us == QLatin1String("wss")) us = QStringLiteral("https");
    if (us != QLatin1String("http") && us != QLatin1String("https")) return false;
    if (pin.scheme.isEmpty()) return true;
    const auto eff = [](const QString &scheme, int port) { return port > 0 ? port : (scheme == QLatin1String("https") ? 443 : 80); };
    if (us == pin.scheme) return eff(us, url.port(-1)) == eff(pin.scheme, pin.port);
    return pin.scheme == QLatin1String("http") && us == QLatin1String("https") && url.port(-1) == (pin.port > 0 && pin.port != 80 ? pin.port : -1);
}

bool RequestGate::allowsUrl(const QUrl &url) const
{
    const QString host = url.host().toLower();
    if (host.isEmpty()) return false;
    QMutexLocker l(&m_mu);
    if (host == m_serverHost && pinOk(m_serverPin, url)) return true;
    if (host == m_extraHost && pinOk(m_extraPin, url)) return true;
    return !m_gatewayHost.isEmpty() && host == m_gatewayHost && pinOk(m_gatewayPin, url);
}

void RequestGate::setGatewayHost(const QString &host, const QString &scheme, int port)
{
    {
        QMutexLocker l(&m_mu);
        const QString h = host.toLower();
        const OriginPin pin{scheme.toLower(), port};
        if (h == m_gatewayHost) { m_gatewayPin = pin; return; }
        m_gatewayHost = h;
        m_gatewayPin = pin;
        if (h.isEmpty()) { m_gwSession.clear(); m_gwExpires = 0; }
    }
    emit gatewayChanged();
    emit accessChanged();
}
QString RequestGate::gatewayHost() const { QMutexLocker l(&m_mu); return m_gatewayHost; }
bool RequestGate::gatewayMode() const { QMutexLocker l(&m_mu); return !m_gatewayHost.isEmpty(); }
QString RequestGate::gatewaySession() const { QMutexLocker l(&m_mu); return m_gwSession; }
qint64 RequestGate::gatewayExpiresAt() const { QMutexLocker l(&m_mu); return m_gwExpires; }
bool RequestGate::gatewayUnpaired() const { QMutexLocker l(&m_mu); return !m_gatewayHost.isEmpty() && m_gwSession.isEmpty(); }

// The one place that words "the gateway refused us": an Oriel gateway address with no session yet needs the device paired (no token exists to
// be wrong); anything else is the legacy Cloudflare Access service-token wording.
QString RequestGate::blockedMessage()
{
    return instance().gatewayUnpaired() ? QCoreApplication::translate("abp::RequestGate", kGatewayUnpairedMessage)
                                        : QCoreApplication::translate("abp::RequestGate", kBlockedMessage);
}

bool RequestGate::hasCredential() const { QMutexLocker l(&m_mu); return m_access.valid() || !m_gwSession.isEmpty(); }

void RequestGate::setGatewaySession(const QString &token, qint64 expiresAt)
{
    {
        QMutexLocker l(&m_mu);
        if (token == m_gwSession && expiresAt == m_gwExpires) return;
        m_gwSession = token;
        m_gwExpires = expiresAt;
    }
    setBlocked(false);   // a fresh session: whatever waited behind the refusal may try again
    emit gatewayChanged();
    emit accessChanged();
}
void RequestGate::clearGatewaySession() { setGatewaySession({}, 0); }

bool RequestGate::allows(const QString &hostIn) const
{
    const QString host = hostIn.toLower();
    if (host.isEmpty()) return false;
    QMutexLocker l(&m_mu);
    // Exact hosts only. A "same registered domain" rule (last two labels) would also match every *.co.uk host and every other user of a
    // shared suffix such as duckdns.org, so a sibling name never gets the credential.
    return host == m_serverHost || host == m_extraHost || (!m_gatewayHost.isEmpty() && host == m_gatewayHost);
}

RequestGate::Headers RequestGate::headersFor(const QUrl &url) const
{
    if (!allowsUrl(url)) return {};
    QMutexLocker l(&m_mu);
    Headers h;
    // A token bound to a host goes there and to the BookBridge host the user tied to it, never to another address the app is pointed at.
    const QString host = url.host().toLower();
    if (m_access.valid() && (m_accessHost.isEmpty() || host == m_accessHost || (!m_extraHost.isEmpty() && host == m_extraHost))) {
        h.append({"CF-Access-Client-Id", m_access.id.toLatin1()});
        h.append({"CF-Access-Client-Secret", m_access.secret.toLatin1()});
    }
    // The session goes to the gateway's own host only (not to the BookBridge host or a sibling subdomain).
    if (!m_gwSession.isEmpty() && url.host().toLower() == m_gatewayHost && pinOk(m_gatewayPin, url)) h.append({QByteArray(kSessionHeader), m_gwSession.toLatin1()});
    return h;
}

void RequestGate::apply(QNetworkRequest &req) const
{
    for (const auto &h : headersFor(req.url())) req.setRawHeader(h.first, h.second);
}

QString RequestGate::scrub(QString text) const
{
    QMutexLocker l(&m_mu);
    if (m_access.secret.size() >= 4) text.replace(m_access.secret, QStringLiteral("<redacted>"));
    if (m_access.id.size() >= 8) text.replace(m_access.id, QStringLiteral("<redacted>"));
    if (m_gwSession.size() >= 16) text.replace(m_gwSession, QStringLiteral("<redacted>"));
    return text;
}

bool RequestGate::isAccessHost(const QString &host)
{
    const QString h = host.toLower();
    return h == QLatin1String("cloudflareaccess.com") || h.endsWith(QLatin1String(".cloudflareaccess.com"));
}

bool RequestGate::isGatewayRefusal(int status, const QList<QNetworkReply::RawHeaderPair> &headers, const QUrl &target)
{
    if (!target.isEmpty() && isAccessHost(target.host())) return true;
    bool serverCloudflare = false, powered = false, json = false, noStore = false, accessHeader = false;
    QByteArray location, gatewayCode;
    for (const auto &h : headers) {
        const QByteArray n = h.first.toLower();
        if (n.startsWith("cf-access")) accessHeader = true;
        if (n == "x-oriel-gateway-error") gatewayCode = h.second.trimmed().toLower();
        if (n == "content-type" && h.second.toLower().startsWith("application/json")) json = true;
        if (n == "cache-control" && h.second.toLower().contains("no-store")) noStore = true;
        if (n == "server" && h.second.trimmed().toLower().startsWith("cloudflare")) serverCloudflare = true;
        if (n == "x-powered-by") powered = true;
        if (n == "location") location = h.second;
    }
    // A cf-access-* header only means "refused" on a refusal: a 401/403 or a redirect (to the login page). A success carrying one is not.
    if (accessHeader && (status == 401 || status == 403 || (status >= 300 && status < 400))) return true;
    // The Oriel Worker marks every error it makes itself with X-Oriel-Gateway-Error: <code>; Audiobookshelf's never carry it. That header is the
    // authoritative sign. It is a refusal of this app when the Worker said 401/403 (no_session, device_revoked); its other errors
    // (429 device_rate_limited, 502 origin_unreachable, 414, 403 query_token_read_only) say nothing about our credential.
    if (!gatewayCode.isEmpty()) return (status == 401 || status == 403) && gatewayCode != "query_token_read_only";
    if ((status == 302 || status == 303 || status == 307) && isAccessHost(QUrl(QString::fromLatin1(location)).host())) return true;
    if (status != 401 && status != 403) return false;
    // Through the Oriel gateway the Worker strips Server and X-Powered-By from Audiobookshelf's answers, so the Access rule below
    // would take every ABS 401 (expired token) for a refusal. Fallback for a gateway that does not send the header: its own errors are the
    // JSON `no-store` kind ({"error":"no_session"|"device_revoked"}), Audiobookshelf's are text.
    if (instance().gatewayMode()) return json && noStore;
    return serverCloudflare && !powered;
}

// A refusal that carries the Worker's own `no_session` marker, from an address we do not yet know as a gateway, means this server is behind an
// Oriel gateway and this device has no session: the first sign-in of a never-paired device. Remember the address as the gateway (so the
// message is the gateway sentence) and tell the app, which starts the pairing request without a second tap.
void RequestGate::noteGatewayFromRefusal(int status, const QByteArray &code, const QUrl &url)
{
    if (status != 401 || code.trimmed().toLower() != "no_session") return;
    if (url.host().isEmpty() || (url.scheme() != QLatin1String("https") && url.scheme() != QLatin1String("http"))) return;
    if (gatewayMode() || hasAccess() || !allows(url.host())) return;
    QUrl origin;
    origin.setScheme(url.scheme());
    origin.setHost(url.host());
    if (url.port() > 0) origin.setPort(url.port());
    setGatewayHost(url.host());
    emit gatewayDetected(origin.toString(QUrl::RemoveUserInfo));
}

void RequestGate::setBlocked(bool b)
{
    if (m_blocked == b) return;
    m_blocked = b;
    emit blockedChanged(b);
}

bool RequestGate::inspect(QNetworkReply *r)
{
    if (!r) return false;
    const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QUrl target = r->property("oriel.accessRedirect").toUrl();
    const bool refused = isGatewayRefusal(status, r->rawHeaderPairs(), target);
    if (refused) {
        setBlocked(true);
        noteGatewayFromRefusal(status, r->rawHeader("X-Oriel-Gateway-Error"), r->request().url());
    }
    else if (status > 0 && allows(r->request().url().host())) setBlocked(false);   // the origin answered: the gateway let us through
    return refused;
}

QNetworkReply *GatedNam::createRequest(Operation op, const QNetworkRequest &orig, QIODevice *body)
{
    if (orig.attribute(RequestGate::kControlRequest).toBool()) return QNetworkAccessManager::createRequest(op, orig, body);
    QNetworkRequest req(orig);
    RequestGate::instance().apply(req);
    // Whoever makes the request (QML covers included), a redirect may not leave the origin: Qt would copy our headers to the new host.
    // Callers that chose a policy themselves (the C++ ones call guardRedirects) keep it.
    const bool ownPolicy = orig.attribute(QNetworkRequest::RedirectPolicyAttribute).isValid();
    if (!ownPolicy) prepareRedirects(req);
    QNetworkReply *reply = QNetworkAccessManager::createRequest(op, req, body);
    if (!reply) return reply;
    // A redirect to an Access login page is the gateway saying "no token": remember it, never follow it.
    connect(reply, &QNetworkReply::redirected, reply, [reply](const QUrl &to) {
        if (RequestGate::isAccessHost(to.host())) {
            reply->setProperty("oriel.accessRedirect", to);
            reply->abort();
        }
    });
    if (!ownPolicy) guardRedirects(reply);   // after the Access check above, so a redirect to a login page is still recognised
    connect(reply, &QNetworkReply::finished, reply, [reply] { RequestGate::instance().inspect(reply); });
    return reply;
}

// ---- log redaction ------------------------------------------------------------------------------------------------

static QtMessageHandler g_prevHandler = nullptr;

QString redactLogText(QString m)
{
    m = RequestGate::instance().scrub(m);
    // Header values that slipped into a message, whatever the secret is.
    static const QRegularExpression re(QStringLiteral("(?i)((?:cf-access-client-(?:id|secret)|x-oriel-session|oriel_session)\\s*[:=]\\s*)[^\\s,;&\"']+"));
    m.replace(re, QStringLiteral("\\1<redacted>"));
    // Audiobookshelf tokens in query strings and key=value text (Qt prints the whole url when an image or request fails).
    static const QRegularExpression tok(QStringLiteral("(?i)((?:access_?|refresh_?|api_?)?(?:token|key)|password|secret)(\\s*=\\s*)[^&\\s,;\"'<>)]+"));
    m.replace(tok, QStringLiteral("\\1\\2<redacted>"));
    // An invite link (oriel://invite?u=..&t=<token>) or an invite landing path (/i/<token>) is a one-shot secret: gone from any log line.
    static const QRegularExpression inviteLink(QStringLiteral("(?i)(oriel://invite)[^\\s'\"<>)]*"));
    m.replace(inviteLink, QStringLiteral("\\1<redacted>"));
    static const QRegularExpression invitePath(QStringLiteral("(?i)(/i/)[A-Za-z0-9_-]{16,}"));
    m.replace(invitePath, QStringLiteral("\\1<redacted>"));
    static const QRegularExpression bearer(QStringLiteral("(?i)(bearer\\s+)[A-Za-z0-9._~+/=-]+"));
    m.replace(bearer, QStringLiteral("\\1<redacted>"));
    static const QRegularExpression userinfo(QStringLiteral("(?i)(https?://)[^/\\s:@]+(?::[^/\\s@]*)?@"));
    m.replace(userinfo, QStringLiteral("\\1<cred>@"));
    // A url keeps scheme, host and port only: paths and queries carry ids, tokens and file names.
    static const QRegularExpression path(QStringLiteral("(?i)(https?://[^/\\s?#'\"<>)]+)[/?#][^\\s'\"<>)]*"));
    m.replace(path, QStringLiteral("\\1/<path>"));
    return m;
}

static void redactingHandler(QtMsgType t, const QMessageLogContext &c, const QString &msg)
{
    const QString m = redactLogText(msg);
    if (g_prevHandler) g_prevHandler(t, c, m);
}

void installRedactingLogHandler()
{
    static bool done = false;
    if (done) return;
    done = true;
    g_prevHandler = qInstallMessageHandler(redactingHandler);
}

} // namespace abp
