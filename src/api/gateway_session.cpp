// SPDX-License-Identifier: MIT
#include "gateway_session.h"
#include "request_gate.h"
#include <QDateTime>

namespace abp {

GatewaySession::GatewaySession(GatewayApi *api, DeviceIdentity *identity, QObject *parent) : QObject(parent), m_api(api), m_identity(identity)
{
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, [this] { fetch(); });
    // The gate saw the gateway refuse a request (session expired early, device revoked): ask for a new session. The answer tells which.
    connect(&RequestGate::instance(), &RequestGate::blockedChanged, this, [this](bool b) {
        if (b && RequestGate::instance().gatewayMode()) refreshNow();
    });
    connect(&RequestGate::instance(), &RequestGate::gatewayRevokedHint, this, [this] { refreshNow(); });
}

QString GatewaySession::stateName(State s)
{
    switch (s) {
    case State::Idle: return QStringLiteral("idle");
    case State::Fetching: return QStringLiteral("fetching");
    case State::Active: return QStringLiteral("active");
    case State::Offline: return QStringLiteral("offline");
    case State::Pending: return QStringLiteral("pending");
    case State::Revoked: return QStringLiteral("revoked");
    case State::Error: return QStringLiteral("error");
    }
    return {};
}

void GatewaySession::setState(State s, const QString &err)
{
    const bool same = s == m_state && err == m_error;
    m_state = s;
    m_error = err;
    if (!same) emit changed();
}

void GatewaySession::start(const QUrl &gateway, const QString &deviceId)
{
    ++m_gen;
    m_api->setBaseUrl(gateway);
    m_deviceId = deviceId;
    m_failures = 0;
    m_inflight = false;
    m_lastFetchMs = 0;
    RequestGate::instance().setGatewayHost(gateway.host(), gateway.scheme(), gateway.port(-1));
    fetch();
}

void GatewaySession::stop()
{
    ++m_gen;
    m_timer.stop();
    m_inflight = false;
    m_deviceId.clear();
    m_expiresAt = 0;
    RequestGate::instance().clearGatewaySession();
    RequestGate::instance().setGatewayHost({});
    setState(State::Idle);
}

void GatewaySession::refreshNow()
{
    if (m_deviceId.isEmpty() || m_state == State::Revoked || m_inflight) return;
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    if (nowMs - m_lastFetchMs < m_forcedGapMs) return;   // a session we just got was refused too: do not loop
    fetch();
}

// The user's "Try again": ask for a session now, whatever the state (a Revoked verdict may be temporary or mistaken; the answer decides again).
void GatewaySession::retryNow()
{
    if (m_deviceId.isEmpty()) return;
    if (m_inflight) { m_retryWanted = true; return; }   // not lost: the answer below asks again at once instead of waiting out a long retry
    m_timer.stop();
    m_failures = 0;
    m_nonceRetries = 0;
    m_clockRetried = false;
    m_lastFetchMs = 0;
    fetch();
}

void GatewaySession::scheduleRetry(int hintMs)
{
    ++m_failures;
    int ms = m_minRetryMs;
    for (int i = 1; i < m_failures && ms < m_maxRetryMs; ++i) ms *= 2;
    ms = qMin(ms, m_maxRetryMs);
    if (hintMs > ms) ms = hintMs;
    m_timer.start(ms);
}

void GatewaySession::fetch()
{
    if (m_deviceId.isEmpty() || m_inflight) return;
    if (!m_identity->ready()) { setState(State::Error, tr("The device key is missing. Request access again.")); return; }
    const auto s = m_identity->signSession(m_deviceId, m_api->serverNow());
    if (!s.ok) { setState(State::Error, tr("Could not sign with the device key.")); return; }
    m_inflight = true;
    m_lastFetchMs = QDateTime::currentMSecsSinceEpoch();
    if (m_state != State::Active) setState(State::Fetching);
    const int gen = m_gen;
    m_api->session(m_deviceId, s, [this, gen](const GwReply &r) {
        if (gen != m_gen) return;
        m_inflight = false;
        onReply(r, gen);
        if (m_retryWanted) {   // a nudge (for example the invite finish) came in while this request was out: its answer may be stale
            m_retryWanted = false;
            if (m_state != State::Active && m_state != State::Revoked) { m_failures = 0; m_timer.start(0); }
        }
    });
}

void GatewaySession::onReply(const GwReply &r, int)
{
    SessionGrant g;
    if (GatewayApi::parseSession(r, &g)) {
        m_failures = 0;
        m_clockRetried = false;
        m_nonceRetries = 0;
        m_expiresAt = g.expiresAt ? g.expiresAt : QDateTime::currentSecsSinceEpoch() + g.expiresIn;
        if (r.body.contains(QStringLiteral("canApprove"))) { m_canApprove = r.body.value(QStringLiteral("canApprove")).toBool(); m_canApproveKnown = true; }
        RequestGate::instance().setGatewaySession(g.token, m_expiresAt);
        setState(State::Active);
        // Silent refresh before it lapses: 20 % of the lifetime early (at least 15 s, at most 5 min), by our own clock from now.
        const int delayMs = m_leadMs > 0 ? qMax(100, g.expiresIn * 1000 - m_leadMs) : qMax(5, g.expiresIn - qBound(15, g.expiresIn / 5, 300)) * 1000;
        m_timer.start(delayMs);
        emit sessionRefreshed(m_expiresAt);
        const QJsonObject prof = r.body.value(QStringLiteral("profile")).toObject();
        const QJsonObject bb = prof.value(QStringLiteral("bookbridge")).toObject();
        // a device that belongs to a person carries profile.user (the Audiobookshelf user name) instead of a shared bookbridge.user
        const QString user = bb.value(QStringLiteral("user")).toString().isEmpty() ? prof.value(QStringLiteral("user")).toString() : bb.value(QStringLiteral("user")).toString();
        // personal: the device belongs to a person (profile.user) and the owner's shared ebook sync login is not what it should use
        const bool personal = !prof.value(QStringLiteral("user")).toString().isEmpty() && bb.value(QStringLiteral("user")).toString().isEmpty();
        if (!bb.value(QStringLiteral("url")).toString().isEmpty())
            emit profileReceived(bb.value(QStringLiteral("url")).toString(), user, bb.value(QStringLiteral("lanUrl")).toString(), personal);
        return;
    }
    const QString e = r.error;
    if (e == QLatin1String("not_approved")) {
        const QString st = r.str("status");
        if (st == QLatin1String("pending")) { setState(State::Pending); scheduleRetry(10000); return; }
        RequestGate::instance().clearGatewaySession();
        m_timer.stop();
        setState(State::Revoked, st == QLatin1String("denied") ? tr("The owner denied this device.") : tr("This device's access was revoked. Request access again."));
        emit revoked();
        return;
    }
    // An approved invite device that has not finished yet gets no full session (403 not_finished): wait, the finish step does not need one.
    if (e == QLatin1String("not_finished")) { setState(State::Pending); scheduleRetry(10000); return; }
    // The gateway forgot us (swept after the grace period, database reset): same as revoked. Only the gateway's own answer counts: it marks
    // it with X-Oriel-Gateway-Error. Any other 404 (a wrong route, a proxy or host in front of the gateway having a bad moment) says nothing
    // about this device and gets the normal backoff below, so a pairing is never declared dead by something that is not the gateway.
    if (e == QLatin1String("unknown_device") && r.fromGateway) {
        RequestGate::instance().clearGatewaySession();
        m_timer.stop();
        setState(State::Revoked, tr("The gateway no longer knows this device. Request access again."));
        emit revoked();
        return;
    }
    if (e == QLatin1String("bad_timestamp") && !m_clockRetried) { m_clockRetried = true; m_timer.start(0); return; }   // serverTime was learned
    // A fresh nonce fixes a one-off collision; a gateway that keeps answering this way gets the normal backoff after two tries.
    if (e == QLatin1String("replayed_nonce") || e == QLatin1String("bad_nonce")) {
        if (m_nonceRetries < 2) { ++m_nonceRetries; m_timer.start(0); return; }
    }
    if (e == QLatin1String("bad_signature")) {   // our key is not the one the gateway has: only a new request fixes it
        RequestGate::instance().clearGatewaySession();
        setState(State::Error, tr("The gateway does not accept this device's key. Request access again."));
        return;
    }
    // Network, 5xx, 429, a 404 that is not the gateway's: the session we hold (if any) stays usable until it expires; try again, slower each time.
    setState(m_expiresAt > QDateTime::currentSecsSinceEpoch() ? State::Active : State::Offline,
             r.network || r.http >= 500 || r.http == 429 ? QString()
             : r.http == 404 ? tr("The gateway address did not answer as expected (HTTP 404). Trying again.") : GatewayApi::describe(r));
    scheduleRetry(r.retryAfterSec * 1000);
}

} // namespace abp
