// SPDX-License-Identifier: MIT
#include "pairing_client.h"
#include <QDateTime>

namespace abp {

PairingClient::PairingClient(GatewayApi *api, DeviceIdentity *identity, QObject *parent) : QObject(parent), m_api(api), m_identity(identity)
{
    m_pollTimer.setSingleShot(true);
    m_expiryTimer.setSingleShot(true);
    connect(&m_pollTimer, &QTimer::timeout, this, &PairingClient::poll);
    connect(&m_expiryTimer, &QTimer::timeout, this, [this] {
        if (m_state == State::Waiting || m_state == State::Starting) { m_pollTimer.stop(); setState(State::Expired); }
    });
}

QString PairingClient::stateName(State s)
{
    switch (s) {
    case State::Idle: return QStringLiteral("idle");
    case State::Starting: return QStringLiteral("starting");
    case State::Waiting: return QStringLiteral("waiting");
    case State::Approved: return QStringLiteral("approved");
    case State::Denied: return QStringLiteral("denied");
    case State::Expired: return QStringLiteral("expired");
    case State::Revoked: return QStringLiteral("revoked");
    case State::Failed: return QStringLiteral("failed");
    }
    return {};
}

int PairingClient::secondsLeft() const
{
    if (m_state != State::Waiting) return 0;
    return int(qMax<qint64>(0, m_expiresAt - QDateTime::currentSecsSinceEpoch()));
}

void PairingClient::setState(State s, const QString &err)
{
    m_state = s;
    m_error = err;
    if (s != State::Waiting && s != State::Starting) { m_pollTimer.stop(); m_expiryTimer.stop(); }
    if (s == State::Denied || s == State::Expired || s == State::Revoked || s == State::Failed || s == State::Idle) m_userCode.clear();
    emit changed();
}

void PairingClient::start(const QUrl &gateway, const QString &name, const QString &platform, const QString &appVersion)
{
    ++m_gen;
    m_pollTimer.stop();
    m_expiryTimer.stop();
    m_claiming = false;
    m_canApprove = false;
    m_resumed = false;
    m_invite = false;
    m_inviteUser.clear();
    m_deviceId.clear();
    m_userCode.clear();
    m_fingerprint = m_identity->fingerprint();
    if (!m_identity->ready() || !gateway.isValid() || gateway.host().isEmpty()) {
        setState(State::Failed, tr("Enter the gateway address (for example https://oriel.example.com)."));
        return;
    }
    m_api->setBaseUrl(gateway);
    setState(State::Starting);
    const int gen = m_gen;
    m_api->pairStart(m_identity->publicJwk(), name, platform, appVersion, [this, gen](const GwReply &r) {
        if (gen != m_gen) return;
        PairStarted p;
        if (!GatewayApi::parsePairStarted(r, &p)) { setState(State::Failed, GatewayApi::describe(r)); return; }
        // The gateway computes the fingerprint from the key we sent. If it differs, something rewrote the key in between:
        // the owner would be comparing against a different key than this device holds. Never go on.
        if (p.fingerprint != m_identity->fingerprint()) {
            setState(State::Failed, tr("The gateway reported a different key fingerprint than this device holds. Do not approve this request."));
            return;
        }
        m_deviceId = p.deviceId;
        m_userCode = p.userCode;
        m_resumed = p.resumed;
        m_fingerprint = p.fingerprint;
        m_expiresAt = QDateTime::currentSecsSinceEpoch() + p.expiresIn;
        m_failures = 0;
        m_clockRetried = false;
        m_nonceRetries = 0;
        m_expiryTimer.start(p.expiresIn * 1000);
        setState(State::Waiting);
        schedulePoll(m_pollMs);
    });
}

void PairingClient::redeem(const QUrl &gateway, const QString &token, const QString &name, const QString &platform, const QString &appVersion)
{
    ++m_gen;
    m_pollTimer.stop();
    m_expiryTimer.stop();
    m_claiming = false;
    m_canApprove = false;
    m_resumed = false;
    m_invite = true;
    m_inviteUser.clear();
    m_deviceId.clear();
    m_userCode.clear();
    m_fingerprint = m_identity->fingerprint();
    if (!m_identity->ready() || !gateway.isValid() || gateway.host().isEmpty()) {
        setState(State::Failed, tr("Enter the gateway address (for example https://oriel.example.com)."));
        return;
    }
    m_api->setBaseUrl(gateway);
    setState(State::Starting);
    sendRedeem(token, name, platform, appVersion, m_gen, false);
}

void PairingClient::sendRedeem(const QString &token, const QString &name, const QString &platform, const QString &appVersion, int gen, bool clockRetried)
{
    const auto s = m_identity->signRedeem(token, m_api->serverNow());
    if (!s.ok) { setState(State::Failed, tr("Could not sign with the device key.")); return; }
    m_api->inviteRedeem(m_identity->publicJwk(), token, name, platform, appVersion, s, [this, gen, token, name, platform, appVersion, clockRetried](const GwReply &r) {
        if (gen != m_gen) return;
        if (!r.ok && r.error == QLatin1String("bad_timestamp") && !clockRetried) { sendRedeem(token, name, platform, appVersion, gen, true); return; }   // the reply taught us the gateway's clock
        InviteRedeemed ir;
        if (!GatewayApi::parseInviteRedeemed(r, &ir)) {
            QString why = GatewayApi::describe(r);
            // The token is burned before the answer is sent: after a dropped connection or a 5xx we cannot tell whether it was used.
            if (r.network) why += QLatin1Char(' ') + tr("If you already tried this invite, it may have been used up; ask the owner for a new one.");
            setState(State::Failed, why);
            return;
        }
        if (ir.fingerprint != m_identity->fingerprint()) {
            setState(State::Failed, tr("The gateway reported a different key fingerprint than this device holds. Do not approve this request."));
            return;
        }
        m_deviceId = ir.deviceId;
        m_inviteUser = ir.username;
        m_fingerprint = ir.fingerprint;
        m_expiresAt = QDateTime::currentSecsSinceEpoch() + ir.expiresIn;
        m_failures = 0;
        m_clockRetried = false;
        m_nonceRetries = 0;
        m_expiryTimer.start(qMin<qint64>(qint64(ir.expiresIn) * 1000, 2000000000));
        if (ir.status == QLatin1String("approved")) {   // a noConfirm invite: nobody has to tap
            setState(State::Approved);
            emit approved(m_deviceId, false);
            return;
        }
        setState(State::Waiting);
        schedulePoll(m_pollMs);
    });
}

void PairingClient::resumeInvite(const QUrl &gateway, const QString &deviceId, qint64 expiresAt, const QString &username)
{
    ++m_gen;
    m_claiming = false;
    m_canApprove = false;
    m_resumed = true;
    m_invite = true;
    m_inviteUser = username;
    m_deviceId = deviceId;
    m_userCode.clear();
    m_fingerprint = m_identity->fingerprint();
    m_expiresAt = expiresAt;
    m_api->setBaseUrl(gateway);
    m_failures = 0;
    m_expiryTimer.start(int(qBound<qint64>(1000, (expiresAt - QDateTime::currentSecsSinceEpoch()) * 1000, qint64(2000000000))));
    setState(State::Waiting);
    schedulePoll(0);
}

void PairingClient::cancel()
{
    m_invite = false;
    m_inviteUser.clear();
    ++m_gen;
    m_claiming = false;
    m_polling = false;
    m_deviceId.clear();
    setState(State::Idle);
}

void PairingClient::schedulePoll(int ms)
{
    if (m_state == State::Waiting) m_pollTimer.start(ms);
}

void PairingClient::backoff(int retryAfterSec)
{
    ++m_failures;
    int ms = m_pollMs;
    for (int i = 0; i < m_failures && ms < m_maxBackoffMs; ++i) ms *= 2;
    ms = qMin(ms, m_maxBackoffMs);
    if (retryAfterSec > 0) ms = qMax(ms, qMin(retryAfterSec * 1000, 120000));
    schedulePoll(ms);
}

void PairingClient::poll()
{
    if (m_state != State::Waiting || m_polling) return;
    const auto s = m_identity->signPoll(m_deviceId, m_api->serverNow());
    if (!s.ok) { setState(State::Failed, tr("Could not sign with the device key.")); return; }
    m_polling = true;
    const int gen = m_gen;
    m_api->pairPoll(m_deviceId, s, [this, gen](const GwReply &r) {
        if (gen != m_gen) return;
        m_polling = false;
        onPoll(r);
    });
}

void PairingClient::onPoll(const GwReply &r)
{
    if (m_state != State::Waiting) return;
    if (!r.ok) {
        if (r.error == QLatin1String("bad_timestamp") && !m_clockRetried) {   // the reply carried serverTime: sign again with the corrected clock
            m_clockRetried = true;
            schedulePoll(0);
            return;
        }
        // A fresh nonce fixes a one-off collision; a gateway that keeps answering this way gets the normal backoff after two tries.
        if (r.error == QLatin1String("replayed_nonce") || r.error == QLatin1String("bad_nonce")) {
            if (m_nonceRetries < 2) { ++m_nonceRetries; schedulePoll(0); return; }
        }
        if (r.http == 404 || r.error == QLatin1String("unknown_device")) { setState(State::Expired); return; }
        if (r.http == 401) { setState(State::Failed, tr("The gateway did not accept this device's signature.")); return; }
        backoff(r.retryAfterSec);   // network, 429, 5xx: keep waiting, slower
        return;
    }
    m_failures = 0;
    m_clockRetried = false;
    m_nonceRetries = 0;
    const QString st = r.str("status");
    if (st == QLatin1String("approved")) {
        m_canApprove = r.body.value(QStringLiteral("canApprove")).toBool();
        setState(State::Approved);
        emit approved(m_deviceId, m_canApprove);
    } else if (st == QLatin1String("denied")) setState(State::Denied);
    else if (st == QLatin1String("expired")) setState(State::Expired);
    else if (st == QLatin1String("revoked")) setState(State::Revoked);
    else {
        if (r.body.value(QStringLiteral("canApprove")).toBool()) m_canApprove = true;
        schedulePoll(m_pollMs);   // pending
    }
}

void PairingClient::claim(const QString &claimCode)
{
    if (m_state != State::Waiting || m_claiming) return;
    const QString code = claimCode.trimmed();
    if (code.isEmpty()) { m_error = tr("Enter the claim code."); emit changed(); return; }
    const auto s = m_identity->signClaim(m_deviceId, m_api->serverNow());
    if (!s.ok) { m_error = tr("Could not sign with the device key."); emit changed(); return; }
    m_claiming = true;
    m_error.clear();
    emit changed();
    const int gen = m_gen;
    m_api->claim(m_deviceId, code, s, [this, gen](const GwReply &r) {
        if (gen != m_gen) return;
        m_claiming = false;
        if (!r.ok) {
            if (r.error == QLatin1String("bad_timestamp")) { m_error = tr("This device's clock is off by too much; try once more."); }
            else m_error = GatewayApi::describe(r);
            emit changed();
            return;
        }
        m_canApprove = r.body.value(QStringLiteral("canApprove")).toBool();
        setState(State::Approved);
        emit approved(m_deviceId, m_canApprove);
    });
}

} // namespace abp
