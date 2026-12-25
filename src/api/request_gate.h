// SPDX-License-Identifier: MIT
// The single choke point for Cloudflare Access (docs/remote-access.md). The user puts Audiobookshelf behind a tunnel whose
// Access policy accepts only a service token, so every outbound request to the server carries
//     CF-Access-Client-Id: <id>.access        CF-Access-Client-Secret: <secret>
// Every QNetworkAccessManager in the app is a GatedNam (makeNam): it adds those headers in createRequest and watches every
// reply for the gateway's refusal. The websocket handshake (QWebSocket takes a request, not a manager) calls apply() itself.
// The headers only go to the server's host (and the BookBridge host), never to an
// unrelated one a redirect might point at. The secret is never logged: scrub() is used by the log handler.
#pragma once
#include <QByteArray>
#include <QList>
#include <QMutex>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QObject>
#include <QPair>
#include <QSet>
#include <QString>
#include <QUrl>

namespace abp {

// One Cloudflare Access service token.
struct CfAccess {
    QString id, secret;
    bool valid() const { return !id.isEmpty() && !secret.isEmpty(); }
    // "<id>:<secret>", the form kept in the secure store.
    QString joined() const { return id + QLatin1Char(':') + secret; }
    // The last n characters of the id before its ".access" suffix: enough to tell two tokens apart, nothing to guess from.
    QString idTail(int n = 4) const { QString s = id; if (s.endsWith(QLatin1String(".access"))) s.chop(7); return s.size() <= n ? s : s.right(n); }

    // Accepts "<id>:<secret>", "oriel-access://<base64 or base64url of '<id>:<secret>' or {"id":..,"secret":..}>", or the two
    // parts separately (`secret` non-empty). Whitespace around parts is dropped. `error` is set when nothing usable results.
    static CfAccess parse(const QString &text, const QString &secret = {}, QString *error = nullptr);
    static QString share(const CfAccess &a);   // "oriel-access://<base64url>"
};

class RequestGate : public QObject {
    Q_OBJECT
public:
    using Headers = QList<QPair<QByteArray, QByteArray>>;
    static RequestGate &instance();

    static const char *kBlockedMessage;   // "Remote access token rejected or missing" (legacy Cloudflare Access wording)
    static const char *kGatewayUnpairedMessage;   // "This server needs the owner's approval before you can sign in."
    // The text to show when the gate refused a request: kGatewayUnpairedMessage while an Oriel gateway address has no session
    // (device not paired), kBlockedMessage otherwise. Translated.
    static QString blockedMessage();
    Q_PROPERTY(bool gatewayUnpaired READ gatewayUnpaired NOTIFY gatewayChanged)

    // `host` binds the token to one host (R3S-5): the headers go there (and to the BookBridge host) and nowhere else, so a sign-in at another
    // address cannot hand it the id and secret. Empty = not bound yet (tests, a token entered before any server address is known).
    void setAccess(const CfAccess &a, const QString &host = {});    // also clears the blocked state
    QString accessHost() const;
    CfAccess access() const;
    bool hasAccess() const;
    // Hosts that receive the headers: exactly the server's, the ebook sync server's and the gateway's. Never a sibling subdomain.
    // `scheme` and `port` (-1 = the scheme's default) pin the origin: when given, headers go only to that scheme and port (an http to https
    // upgrade of the same port is fine), never to another port or to plain http on the same name. Empty `scheme` means "host only".
    void setServerHost(const QString &host, const QString &scheme = {}, int port = -1);
    void setExtraHost(const QString &host, const QString &scheme = {}, int port = -1);
    void setServerOrigin(const QUrl &u) { setServerHost(u.host(), u.scheme(), u.port(-1)); }
    void setExtraOrigin(const QUrl &u) { setExtraHost(u.host(), u.scheme(), u.port(-1)); }
    bool allows(const QString &host) const;
    bool allowsUrl(const QUrl &url) const;   // host and (when recorded) scheme + port

    // Adds the two headers when a credential is set and the request's host is allowed. Idempotent. Thread-safe.
    void apply(QNetworkRequest &req) const;
    Headers headersFor(const QUrl &url) const;

    // ---- Oriel gateway mode (docs/remote-access.md, src/api/gateway_*.h) ----
    // The Worker gateway needs no Cloudflare secret on the device: only a short-lived session, sent as `X-Oriel-Session` (headers). The gateway also accepts
    // `?oriel_session=` on GET/HEAD urls, but the app never builds such a url. The session goes to the gateway's host only, never to another host.
    void setGatewayHost(const QString &host, const QString &scheme = {}, int port = -1);   // "" leaves gateway mode
    QString gatewayHost() const;
    bool gatewayMode() const;
    void setGatewaySession(const QString &token, qint64 expiresAt);   // also clears the blocked state
    void clearGatewaySession();
    QString gatewaySession() const;
    void reportGatewayRevoked() { emit gatewayRevokedHint(); }
    qint64 gatewayExpiresAt() const;
    bool gatewayUnpaired() const;    // gateway address set, no session: the device is not paired (or not yet fetched) - the sign-in banner/error cue
    bool hasCredential() const;      // a Cloudflare Access token or a gateway session is set
    static const char *kSessionHeader;              // "X-Oriel-Session"
    static const char *kSessionParam;               // "oriel_session"
    // Requests that talk to the gateway itself (pairing, session fetch) carry this attribute: the gate neither adds credentials nor
    // reads their answer as "the gateway refused the app".
    static constexpr QNetworkRequest::Attribute kControlRequest = QNetworkRequest::Attribute(QNetworkRequest::User + 41);

    // Removes the secret and the id from text about to be shown or logged.
    QString scrub(QString text) const;

    // The gateway refused us (token missing, wrong or revoked, or an Access login page was offered). Set by inspect().
    bool blocked() const { return m_blocked; }
    // Looks at a finished reply: true when it is the gateway's refusal (and the state is updated); a normal answer from the
    // origin clears the state. Safe to call more than once for the same reply.
    bool inspect(QNetworkReply *reply);
    // The pure part: is this response the gateway's refusal rather than Audiobookshelf's own 401?
    //   - a `cf-access-*` response header on a 401/403 or a redirect, or
    //   - a 302/303/307 whose Location is on *.cloudflareaccess.com (also when the redirect was refused and the reply aborted), or
    //   - 401/403 from `server: cloudflare` without `x-powered-by` (Audiobookshelf is Express and sets it; the edge's page does not).
    static bool isGatewayRefusal(int status, const QList<QNetworkReply::RawHeaderPair> &headers, const QUrl &target = {});
    static bool isAccessHost(const QString &host);

    void setBlockedForTest(bool b) { setBlocked(b); }
    void resetForTest();

signals:
    void accessChanged();
    void gatewayRevokedHint();   // something saw "device revoked" (a websocket closed with 4401): the session fetch will confirm
    void gatewayDetected(const QString &origin);   // a refusal marked no_session came from an address not known as a gateway: pair there ("https://host[:port]")
    void gatewayChanged();    // gateway host or session changed (accessChanged is emitted too)
    void blockedChanged(bool blocked);

private:
    RequestGate() = default;
    void setBlocked(bool b);
    void noteGatewayFromRefusal(int status, const QByteArray &code, const QUrl &url);
    mutable QMutex m_mu;
    CfAccess m_access;
    QString m_accessHost;
    struct OriginPin { QString scheme; int port = -1; };
    static bool pinOk(const OriginPin &pin, const QUrl &url);
    QString m_serverHost, m_extraHost, m_gatewayHost, m_gwSession;
    OriginPin m_serverPin, m_extraPin, m_gatewayPin;
    qint64 m_gwExpires = 0;
    bool m_blocked = false;
};

// A manager that applies the gate to every request and inspects every reply.
class GatedNam : public QNetworkAccessManager {
    Q_OBJECT
public:
    using QNetworkAccessManager::QNetworkAccessManager;
protected:
    QNetworkReply *createRequest(Operation op, const QNetworkRequest &req, QIODevice *body) override;
};

// The only way production code makes a manager (tests/api/tst_remote_access.cpp scans the sources for a bare one).
inline QNetworkAccessManager *makeNam(QObject *parent = nullptr) { return new GatedNam(parent); }

// Chains a log handler that removes the Access secret and id from every message (a safety net: callers must not log them).
void installRedactingLogHandler();
// The redaction the handler applies, for sinks that are not reached through it (the Android persistent log): Access id/secret, gateway
// session, `token=`-style parameters, Bearer values, user:pass@, and every url cut to scheme://host/<path>.
QString redactLogText(QString text);

} // namespace abp
