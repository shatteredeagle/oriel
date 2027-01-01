// SPDX-License-Identifier: MIT
// The wire contract of the Oriel pairing gateway (oriel-gateway docs/API.md), and nothing else: every endpoint path, every JSON
// shape and every error code the client knows lives in gateway_api.cpp, so a change on the server touches this file only.
// The state machines (pairing_client, gateway_session) work with the typed results below.
//
// Requests are marked RequestGate::kControlRequest: they carry no credential and a refusal is not read as "the app is blocked".
#pragma once
#include "device_identity.h"
#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <QUrl>
#include <functional>

namespace abp {

struct GwReply {
    bool ok = false;            // 2xx with a JSON object
    bool network = false;       // never reached the gateway (DNS, TLS, timeout, no answer): worth retrying
    int http = 0;
    QString error;              // gateway error code ("bad_signature", "not_approved", ...) or a short network message
    bool fromGateway = false;   // the Worker itself answered: it sent X-Oriel-Gateway-Error (the authoritative marker; the body's `error` is the fallback)
    QJsonObject body;
    int retryAfterSec = 0;      // 429
    qint64 serverTime = 0;      // from body.serverTime or the Date header; 0 when unknown
    QString str(const char *k) const { return body.value(QLatin1String(k)).toString(); }
};

struct PairStarted { QString deviceId, userCode, fingerprint; int expiresIn = 0; bool resumed = false; };   // resumed: 200, the gateway re-found our still-pending request
struct InviteRedeemed { QString deviceId, username, fingerprint, status; int expiresIn = 0; };   // status: pending | approved (noConfirm invite)
struct InviteProvisioned { QString absUser, absUrl, bbUrl, bbLanUrl, bbUser, bbKey; };          // /invite/finish and /device/credentials
struct SessionGrant { QString token; qint64 expiresAt = 0; int expiresIn = 0; };

class GatewayApi : public QObject {
    Q_OBJECT
public:
    using Reply = std::function<void(const GwReply &)>;
    explicit GatewayApi(QNetworkAccessManager *nam, QObject *parent = nullptr);

    void setBaseUrl(const QUrl &u) { m_base = u; }
    QUrl baseUrl() const { return m_base; }
    // The gateway's clock minus ours, learned from `serverTime` and Date headers: signed challenges use serverNow().
    qint64 serverNow() const;
    void noteServerTime(qint64 serverUnix);

    // POST /pair/start
    void pairStart(const QJsonObject &publicJwk, const QString &name, const QString &platform, const QString &appVersion, Reply cb);
    static bool parsePairStarted(const GwReply &r, PairStarted *out);
    // POST /pair/poll: r.str("status") is pending|approved|denied|expired|revoked
    void pairPoll(const QString &deviceId, const DeviceIdentity::Signed &s, Reply cb);
    // POST /session
    void session(const QString &deviceId, const DeviceIdentity::Signed &s, Reply cb);
    static bool parseSession(const GwReply &r, SessionGrant *out);
    // POST /pair/claim  (first-device bootstrap with the one-time code printed by `npm run claim`)
    void claim(const QString &deviceId, const QString &claimCode, const DeviceIdentity::Signed &s, Reply cb);
    // POST /admin/approve with a device-signed `approver` (only a device the owner allowed to approve may do this)
    void approve(const QString &approverId, const QString &targetId, const QString &userCode, const DeviceIdentity::Signed &s, Reply cb);

    // Device-signed management (the actor must be approved with canApprove): POST /device/pending, /device/devices, /device/deny, /device/revoke.
    // r.body has "pending" / "devices" (arrays of rows, see parseRows) or {"ok":true}.
    void listPending(const QString &actorId, const DeviceIdentity::Signed &s, Reply cb);
    void listDevices(const QString &actorId, const DeviceIdentity::Signed &s, Reply cb);
    void deny(const QString &actorId, const QString &targetId, const DeviceIdentity::Signed &s, Reply cb);
    void revoke(const QString &actorId, const QString &targetId, const DeviceIdentity::Signed &s, Reply cb);
    // The rows under `key` as a plain array of objects (only the documented, non-secret fields).
    static QJsonArray parseRows(const GwReply &r, const char *key);

    // Invites (docs/API.md "Invites"). POST /invite/redeem: the NEW key signs `redeem|<token as sent>|<nonce>|<ts>` (proof of possession).
    void inviteRedeem(const QJsonObject &publicJwk, const QString &token, const QString &name, const QString &platform, const QString &appVersion,
                      const DeviceIdentity::Signed &s, Reply cb);
    static bool parseInviteRedeemed(const GwReply &r, InviteRedeemed *out);
    // POST /invite/finish: the chosen password goes to the gateway once, in memory on the other side.
    void inviteFinish(const QString &deviceId, const QString &password, const DeviceIdentity::Signed &s, Reply cb);
    // POST /device/credentials: the ebook sync login again (second device, key rotation, "Refetch").
    void deviceCredentials(const QString &deviceId, const DeviceIdentity::Signed &s, Reply cb);
    // finish: absUser and bookbridge.{user,key} are required; credentials: only bookbridge.{user,key}.
    static bool parseProvisioned(const GwReply &r, InviteProvisioned *out, bool needAbsUser);

    // Plain text for an error code, for the UI.
    static QString describe(const GwReply &r);

private:
    void post(const QString &path, const QJsonObject &body, Reply cb);
    QNetworkAccessManager *m_nam;
    QUrl m_base;
    qint64 m_offset = 0;
};

} // namespace abp
