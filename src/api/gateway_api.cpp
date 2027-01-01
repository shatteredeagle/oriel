// SPDX-License-Identifier: MIT
#include "gateway_api.h"
#include "request_gate.h"
#include <QDateTime>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QPointer>

namespace abp {

GatewayApi::GatewayApi(QNetworkAccessManager *nam, QObject *parent) : QObject(parent), m_nam(nam) {}

qint64 GatewayApi::serverNow() const { return QDateTime::currentSecsSinceEpoch() + m_offset; }
void GatewayApi::noteServerTime(qint64 serverUnix)
{
    if (serverUnix > 1000000000) m_offset = serverUnix - QDateTime::currentSecsSinceEpoch();
}

void GatewayApi::post(const QString &path, const QJsonObject &body, Reply cb)
{
    QUrl u = m_base;
    QString p = u.path();
    while (p.endsWith(QLatin1Char('/'))) p.chop(1);
    u.setPath(p + path);
    QNetworkRequest req(u);
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("oriel"));
    req.setAttribute(RequestGate::kControlRequest, true);
    req.setTransferTimeout(15000);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    QNetworkReply *r = m_nam->post(req, QJsonDocument(body).toJson(QJsonDocument::Compact));
    QPointer<GatewayApi> self(this);
    connect(r, &QNetworkReply::finished, this, [self, r, cb] {
        r->deleteLater();
        if (!self) return;
        GwReply out;
        out.http = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray raw = r->readAll();
        const QJsonDocument doc = QJsonDocument::fromJson(raw);
        if (doc.isObject()) out.body = doc.object();
        const QByteArray date = r->rawHeader("Date");
        if (!date.isEmpty()) {
            const QDateTime d = QDateTime::fromString(QString::fromLatin1(date), Qt::RFC2822Date);
            if (d.isValid()) out.serverTime = d.toSecsSinceEpoch();
        }
        if (out.body.value(QStringLiteral("serverTime")).isDouble()) out.serverTime = qint64(out.body.value(QStringLiteral("serverTime")).toDouble());
        if (out.serverTime) self->noteServerTime(out.serverTime);
        out.retryAfterSec = r->rawHeader("Retry-After").toInt();
        const QString hdrError = QString::fromLatin1(r->rawHeader("X-Oriel-Gateway-Error")).trimmed();
        out.fromGateway = !hdrError.isEmpty();
        if (out.http == 0 || !doc.isObject()) {
            out.network = out.http == 0 || out.http >= 500;
            out.error = out.http == 0 ? r->errorString() : QStringLiteral("unexpected answer (HTTP %1)").arg(out.http);
            if (out.http >= 500 && !doc.isObject()) out.error = QStringLiteral("gateway error (HTTP %1)").arg(out.http);
            if (out.fromGateway && out.http != 0 && !(out.http >= 200 && out.http < 300)) out.error = hdrError;   // the header names it even without a JSON body
            cb(out);
            return;
        }
        if (out.http >= 200 && out.http < 300) out.ok = true;
        else out.error = !hdrError.isEmpty() ? hdrError : out.str("error");
        if (out.http >= 500) out.network = true;
        cb(out);
    });
}

void GatewayApi::pairStart(const QJsonObject &jwk, const QString &name, const QString &platform, const QString &appVersion, Reply cb)
{
    post(QStringLiteral("/pair/start"), {{"publicKey", jwk}, {"name", name.left(64)}, {"platform", platform.left(32)}, {"appVersion", appVersion.left(32)}}, std::move(cb));
}

bool GatewayApi::parsePairStarted(const GwReply &r, PairStarted *o)
{
    if (!r.ok) return false;
    o->deviceId = r.str("deviceId");
    o->userCode = r.str("userCode");
    o->fingerprint = r.str("fingerprint");
    o->expiresIn = r.body.value(QStringLiteral("expiresIn")).toInt();
    o->resumed = r.http == 200 && r.body.value(QStringLiteral("resumed")).toBool();
    return !o->deviceId.isEmpty() && !o->userCode.isEmpty() && o->expiresIn > 0;
}

static QJsonObject signedBody(const QString &deviceId, const DeviceIdentity::Signed &s)
{
    return {{"deviceId", deviceId}, {"nonce", s.nonce}, {"ts", double(s.ts)}, {"sig", s.sig}};
}

void GatewayApi::pairPoll(const QString &deviceId, const DeviceIdentity::Signed &s, Reply cb) { post(QStringLiteral("/pair/poll"), signedBody(deviceId, s), std::move(cb)); }
void GatewayApi::session(const QString &deviceId, const DeviceIdentity::Signed &s, Reply cb) { post(QStringLiteral("/session"), signedBody(deviceId, s), std::move(cb)); }

bool GatewayApi::parseSession(const GwReply &r, SessionGrant *o)
{
    if (!r.ok) return false;
    o->token = r.str("token");
    o->expiresAt = qint64(r.body.value(QStringLiteral("expiresAt")).toDouble());
    o->expiresIn = r.body.value(QStringLiteral("expiresIn")).toInt();
    return !o->token.isEmpty() && o->expiresIn > 0;
}

void GatewayApi::claim(const QString &deviceId, const QString &claimCode, const DeviceIdentity::Signed &s, Reply cb)
{
    QJsonObject b = signedBody(deviceId, s);
    b.insert(QStringLiteral("claimCode"), claimCode);
    post(QStringLiteral("/pair/claim"), b, std::move(cb));
}

void GatewayApi::approve(const QString &approverId, const QString &targetId, const QString &userCode, const DeviceIdentity::Signed &s, Reply cb)
{
    post(QStringLiteral("/admin/approve"),
         {{"deviceId", targetId}, {"userCode", userCode},
          {"approver", QJsonObject{{"deviceId", approverId}, {"nonce", s.nonce}, {"ts", double(s.ts)}, {"sig", s.sig}}}},
         std::move(cb));
}

void GatewayApi::listPending(const QString &a, const DeviceIdentity::Signed &s, Reply cb) { post(QStringLiteral("/device/pending"), signedBody(a, s), std::move(cb)); }
void GatewayApi::listDevices(const QString &a, const DeviceIdentity::Signed &s, Reply cb) { post(QStringLiteral("/device/devices"), signedBody(a, s), std::move(cb)); }
void GatewayApi::deny(const QString &a, const QString &t, const DeviceIdentity::Signed &s, Reply cb)
{
    QJsonObject b = signedBody(a, s);
    b.insert(QStringLiteral("targetId"), t);
    post(QStringLiteral("/device/deny"), b, std::move(cb));
}
void GatewayApi::revoke(const QString &a, const QString &t, const DeviceIdentity::Signed &s, Reply cb)
{
    QJsonObject b = signedBody(a, s);
    b.insert(QStringLiteral("targetId"), t);
    post(QStringLiteral("/device/revoke"), b, std::move(cb));
}

QJsonArray GatewayApi::parseRows(const GwReply &r, const char *key)
{
    static const char *const kFields[] = {"deviceId", "name", "platform", "appVersion", "fingerprint", "status", "canApprove",
                                          "createdAt", "expiresAt", "approvedAt", "revokedAt", "lastSeen"};
    QJsonArray out;
    if (!r.ok) return out;
    const QJsonArray in = r.body.value(QLatin1String(key)).toArray();
    for (const QJsonValue &v : in) {
        const QJsonObject o = v.toObject();
        if (!o.value(QStringLiteral("deviceId")).isString()) continue;
        QJsonObject row;
        for (const char *f : kFields) if (o.contains(QLatin1String(f))) row.insert(QLatin1String(f), o.value(QLatin1String(f)));
        out.append(row);
    }
    return out;
}

void GatewayApi::inviteRedeem(const QJsonObject &jwk, const QString &token, const QString &name, const QString &platform, const QString &appVersion,
                              const DeviceIdentity::Signed &s, Reply cb)
{
    post(QStringLiteral("/invite/redeem"),
         {{"token", token}, {"name", name.left(64)}, {"platform", platform.left(32)}, {"appVersion", appVersion.left(32)}, {"publicKey", jwk},
          {"nonce", s.nonce}, {"ts", double(s.ts)}, {"sig", s.sig}},
         std::move(cb));
}

bool GatewayApi::parseInviteRedeemed(const GwReply &r, InviteRedeemed *o)
{
    if (!r.ok) return false;
    o->deviceId = r.str("deviceId");
    o->username = r.str("username");
    o->fingerprint = r.str("fingerprint");
    o->status = r.str("status");
    o->expiresIn = r.body.value(QStringLiteral("expiresIn")).toInt();
    return !o->deviceId.isEmpty() && o->expiresIn > 0 && (o->status == QLatin1String("pending") || o->status == QLatin1String("approved"));
}

void GatewayApi::inviteFinish(const QString &deviceId, const QString &password, const DeviceIdentity::Signed &s, Reply cb)
{
    QJsonObject b = signedBody(deviceId, s);
    b.insert(QStringLiteral("password"), password);
    post(QStringLiteral("/invite/finish"), b, std::move(cb));
}

void GatewayApi::deviceCredentials(const QString &deviceId, const DeviceIdentity::Signed &s, Reply cb) { post(QStringLiteral("/device/credentials"), signedBody(deviceId, s), std::move(cb)); }

bool GatewayApi::parseProvisioned(const GwReply &r, InviteProvisioned *o, bool needAbsUser)
{
    if (!r.ok) return false;
    const QJsonObject bb = r.body.value(QStringLiteral("bookbridge")).toObject();
    o->absUser = r.str("absUser");
    o->absUrl = r.body.value(QStringLiteral("abs")).toObject().value(QStringLiteral("url")).toString();
    o->bbUrl = bb.value(QStringLiteral("url")).toString();
    o->bbLanUrl = bb.value(QStringLiteral("lanUrl")).toString();
    o->bbUser = bb.value(QStringLiteral("user")).toString();
    o->bbKey = bb.value(QStringLiteral("key")).toString();
    return !o->bbUser.isEmpty() && !o->bbKey.isEmpty() && (!needAbsUser || !o->absUser.isEmpty());
}

QString GatewayApi::describe(const GwReply &r)
{
    // Invite answers first: a 502 from the Worker itself is not "could not reach the gateway".
    if (r.error == QLatin1String("provision_failed")) return QObject::tr("The server could not create your account just now. Nothing was lost; try again in a moment.");
    if (r.error == QLatin1String("frontdoor_unavailable")) return QObject::tr("The server could not look up your ebook sync login just now. Try again in a moment.");
    if (r.error == QLatin1String("provision_cap")) return QObject::tr("The server has set up several accounts today and will not add another until tomorrow. Tell the owner.");
    if (r.error == QLatin1String("bad_invite")) return QObject::tr("That invite is wrong, already used or has expired. Ask the owner for a new one.");
    if (r.error == QLatin1String("bad_password")) return QObject::tr("That password was not accepted. Use 8 to 200 characters.");
    if (r.error == QLatin1String("already_finished")) return QObject::tr("This device's account was already set up.");
    if (r.error == QLatin1String("user_disabled")) return QObject::tr("This account is switched off. Ask the owner.");
    if (r.error == QLatin1String("not_invite_device")) return QObject::tr("This device was not set up with an invite, so the server has nothing to fetch for it.");
    if (r.error == QLatin1String("no_credentials")) return QObject::tr("The server has no ebook sync login for you yet.");
    if (r.network) return QObject::tr("Could not reach the gateway. Check the address and your connection.");
    const QString e = r.error;
    if (e == QLatin1String("rate_limited")) return QObject::tr("Too many attempts. Wait a minute and try again.");
    if (e == QLatin1String("pending_cap")) return QObject::tr("The gateway has too many open requests. Try again in a few minutes.");
    if (e == QLatin1String("pending_cap_ip")) return QObject::tr("This network already has several open requests. Wait for the owner to answer them, or try again in a few minutes.");
    if (e == QLatin1String("device_rate_limited")) return QObject::tr("This device is sending requests too fast. The app will slow down; try again in a minute.");
    if (e == QLatin1String("device_revoked")) return QObject::tr("This device's access was revoked.");
    if (e == QLatin1String("no_session")) return QObject::tr("The gateway session ended. The app is asking for a new one.");
    if (e == QLatin1String("origin_unreachable") || e == QLatin1String("upstream_error"))
        return QObject::tr("The gateway is up, but your Audiobookshelf server behind it did not answer. Try again in a moment.");
    if (e == QLatin1String("bad_metadata") || e == QLatin1String("bad_public_key") || e == QLatin1String("bad_json") || e == QLatin1String("too_large"))
        return QObject::tr("The gateway did not accept this request (%1). Update Oriel, then try again.").arg(e);
    if (e == QLatin1String("restore_expired")) return QObject::tr("That device was removed too long ago to bring back. It must request access again.");
    if (e == QLatin1String("not_revoked")) return QObject::tr("That device is not revoked.");
    if (e == QLatin1String("internal")) return QObject::tr("The gateway had an internal problem. Try again in a moment.");
    if (e == QLatin1String("bad_claim")) return QObject::tr("That claim code is wrong, used or expired.");
    if (e == QLatin1String("wrong_code")) return QObject::tr("That code does not match. Check it on the other device.");
    if (e == QLatin1String("code_burned")) return QObject::tr("Too many wrong codes: that request was cancelled. The other device must ask again.");
    if (e == QLatin1String("approver_not_allowed")) return QObject::tr("This device is not allowed to approve other devices.");
    if (e == QLatin1String("not_pending")) return QObject::tr("That request is no longer waiting.");
    if (e == QLatin1String("unknown_device")) return QObject::tr("The gateway does not know that device.");
    if (e == QLatin1String("bad_timestamp")) return QObject::tr("This device's clock is off. Fix the time and try again.");
    if (e == QLatin1String("cannot_revoke_self")) return QObject::tr("A device cannot revoke itself. Ask the owner, or use Disconnect this device.");
    if (e == QLatin1String("last_approver")) return QObject::tr("That is the last device allowed to approve others, so it cannot be revoked.");
    if (e == QLatin1String("not_finished")) return QObject::tr("Your account is not set up yet.");
    if (e == QLatin1String("not_approved")) return QObject::tr("That device is not approved (any more).");
    if (e == QLatin1String("bad_target")) return QObject::tr("That is not a valid device.");
    if (e == QLatin1String("replayed_nonce")) return QObject::tr("The gateway saw that request twice. Try again.");
    if (e.isEmpty()) return QObject::tr("The gateway did not answer as expected.");
    return QObject::tr("The gateway refused the request (%1).").arg(e);
}

} // namespace abp
