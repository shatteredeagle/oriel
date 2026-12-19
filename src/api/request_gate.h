// SPDX-License-Identifier: MIT
// The single choke point for Cloudflare Access (docs/remote-access.md). The user puts Audiobookshelf behind a tunnel whose
// Access policy accepts only a service token, so every outbound request to the server carries
//     CF-Access-Client-Id: <id>.access        CF-Access-Client-Secret: <secret>
// Every QNetworkAccessManager in the app is a GatedNam (makeNam): it adds those headers in createRequest and watches every
// reply for the gateway's refusal. The websocket handshake (QWebSocket takes a request, not a manager) calls apply() itself.
// The headers only go to the server's host (and the BookBridge host, and hosts of the same registered domain), never to an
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

    static const char *kBlockedMessage;   // "Remote access token rejected or missing"

    void setAccess(const CfAccess &a);    // also clears the blocked state
    CfAccess access() const;
    bool hasAccess() const;
    // Hosts that receive the headers: the server's, the ebook sync server's, and anything under the same registered domain
    // as the server (the last two labels; an IP address or single-label host matches only itself).
    void setServerHost(const QString &host);
    void setExtraHost(const QString &host);
    bool allows(const QString &host) const;

    // Adds the two headers when a credential is set and the request's host is allowed. Idempotent. Thread-safe.
    void apply(QNetworkRequest &req) const;
    Headers headersFor(const QUrl &url) const;

    // Removes the secret and the id from text about to be shown or logged.
    QString scrub(QString text) const;

    // The gateway refused us (token missing, wrong or revoked, or an Access login page was offered). Set by inspect().
    bool blocked() const { return m_blocked; }
    // Looks at a finished reply: true when it is the gateway's refusal (and the state is updated); a normal answer from the
    // origin clears the state. Safe to call more than once for the same reply.
    bool inspect(QNetworkReply *reply);
    // The pure part: is this response the gateway's refusal rather than Audiobookshelf's own 401?
    //   - any `cf-access-*` response header, or
    //   - a 302/303/307 whose Location is on *.cloudflareaccess.com (also when the redirect was refused and the reply aborted), or
    //   - 401/403 from `server: cloudflare` without `x-powered-by` (Audiobookshelf is Express and sets it; the edge's page does not).
    static bool isGatewayRefusal(int status, const QList<QNetworkReply::RawHeaderPair> &headers, const QUrl &target = {});
    static bool isAccessHost(const QString &host);

    void setBlockedForTest(bool b) { setBlocked(b); }
    void resetForTest();

signals:
    void accessChanged();
    void blockedChanged(bool blocked);

private:
    RequestGate() = default;
    void setBlocked(bool b);
    static QString baseDomain(const QString &host);
    mutable QMutex m_mu;
    CfAccess m_access;
    QString m_serverHost, m_extraHost;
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

} // namespace abp
