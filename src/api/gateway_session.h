// SPDX-License-Identifier: MIT
// The session half of the Oriel gateway client: an approved device trades a signed challenge for a short-lived session
// (POST /session) and keeps one valid in RequestGate, so every request and media url carries a live X-Oriel-Session.
//
//   Idle -> Fetching -> Active --(silent refresh before expiry)--> Fetching -> Active
//                         Fetching -> Offline (network/5xx/429: retry with backoff, the old session stays until it expires)
//                         Fetching -> Pending (the gateway says "not approved: pending": retry slowly)
//                         Fetching -> Revoked (not_approved denied/expired/revoked, `unknown_device` WITH the X-Oriel-Gateway-Error header:
//                                       clears the session, stops until the user presses Try again. Another 404 is only Offline, with backoff)
//
// Triggers beyond the timer: the gate saw a refusal (401 no_session / 403 device_revoked: refreshNow, at most once per 5 s) and a
// websocket closed with 4401 `device_revoked` (RequestGate::gatewayRevokedHint) both end in a fresh /session whose answer is the truth.
#pragma once
#include "gateway_api.h"
#include <QObject>
#include <QTimer>

namespace abp {

class GatewaySession : public QObject {
    Q_OBJECT
public:
    enum class State { Idle, Fetching, Active, Offline, Pending, Revoked, Error };
    Q_ENUM(State)
    GatewaySession(GatewayApi *api, DeviceIdentity *identity, QObject *parent = nullptr);

    State state() const { return m_state; }
    QString error() const { return m_error; }
    QString deviceId() const { return m_deviceId; }
    bool canApprove() const { return m_canApprove; }
    bool canApproveKnown() const { return m_canApproveKnown; }   // the gateway told us (a future `canApprove` field of /session)
    qint64 expiresAt() const { return m_expiresAt; }
    static QString stateName(State s);

    // Begin keeping a session for this approved device on this gateway. Fetches at once.
    void start(const QUrl &gateway, const QString &deviceId);
    void stop();                       // forget the session (RequestGate too); state Idle
    void refreshNow();                 // a refusal was seen: fetch a new session (rate limited)
    void retryNow();                   // the user pressed "Try again": fetch now, also out of Revoked (the answer decides again)

    // Test seams.
    void setRetryIntervals(int minMs, int maxMs) { m_minRetryMs = minMs; m_maxRetryMs = maxMs; }
    void setMinForcedGapMs(int ms) { m_forcedGapMs = ms; }
    void setRefreshLeadMs(int ms) { m_leadMs = ms; }   // refresh this long before expiry (0: 20 % of the lifetime, 15 s..5 min)

signals:
    void changed();
    void sessionRefreshed(qint64 expiresAt);
    void revoked();
    void profileReceived(const QString &bookbridgeUrl, const QString &bookbridgeUser, const QString &bookbridgeLanUrl, bool personal = false);   // /session carried the owner's defaults (profile.bookbridge). personal: profile.user is set (a device linked to a person) and no shared bookbridge.user

private:
    void fetch();
    void onReply(const GwReply &r, int gen);
    void setState(State s, const QString &err = {});
    void scheduleRetry(int hintMs = 0);
    GatewayApi *m_api;
    DeviceIdentity *m_identity;
    QTimer m_timer;
    State m_state = State::Idle;
    QString m_error, m_deviceId;
    qint64 m_expiresAt = 0;
    bool m_canApprove = false, m_canApproveKnown = false, m_inflight = false, m_clockRetried = false;
    bool m_retryWanted = false;   // retryNow() arrived while a request was in flight: fetch again as soon as its answer is in
    int m_nonceRetries = 0;   // replayed_nonce / bad_nonce answers retried at once (at most two in a row)
    int m_failures = 0, m_gen = 0, m_minRetryMs = 2000, m_maxRetryMs = 60000, m_forcedGapMs = 5000, m_leadMs = 0;
    qint64 m_lastFetchMs = 0;
};

} // namespace abp
