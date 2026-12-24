// SPDX-License-Identifier: MIT
// The pairing half of the Oriel gateway client: ask for access, show the code and the key fingerprint, wait for the owner.
//
//   Idle -> Starting -> Waiting -> Approved
//                          |-> Denied | Expired | Revoked      (final; the user asks again)
//             Starting/Waiting -> Failed                         (the gateway said no, e.g. rate limited; the user may retry)
//
// While Waiting the device polls /pair/poll with a signed nonce: every 3 s, backing off 6, 12, 24, 30 s after network errors or
// 429s (Retry-After honoured), and gives up locally when the code's lifetime has passed (Expired). The state, the code and the
// fingerprint are what the UI shows; nothing here is a secret (the code is useless without the owner's approval).
#pragma once
#include "gateway_api.h"
#include <QObject>
#include <QTimer>

namespace abp {

class PairingClient : public QObject {
    Q_OBJECT
public:
    enum class State { Idle, Starting, Waiting, Approved, Denied, Expired, Revoked, Failed };
    Q_ENUM(State)
    PairingClient(GatewayApi *api, DeviceIdentity *identity, QObject *parent = nullptr);

    State state() const { return m_state; }
    QString userCode() const { return m_userCode; }
    QString fingerprint() const { return m_fingerprint; }
    QString deviceId() const { return m_deviceId; }
    QString error() const { return m_error; }          // text for Failed (and the claim path)
    bool canApprove() const { return m_canApprove; }   // the gateway said this device may approve others (claim)
    bool resumed() const { return m_resumed; }         // the gateway re-found our pending request (same code) instead of making a new one
    qint64 expiresAt() const { return m_expiresAt; }   // local epoch seconds of the code's end
    int secondsLeft() const;                           // of the code's lifetime while Waiting
    static QString stateName(State s);

    // The key must exist (DeviceIdentity::ready()); the manager makes it. `gateway` is the gateway's base URL.
    void start(const QUrl &gateway, const QString &name, const QString &platform, const QString &appVersion);
    void cancel();
    // First-device claim: the one-time code from the owner's `npm run claim`. Needs a Waiting request.
    void claim(const QString &claimCode);
    bool claiming() const { return m_claiming; }

    // Test seams: poll cadence and backoff ceiling.
    void setIntervals(int pollMs, int maxBackoffMs) { m_pollMs = pollMs; m_maxBackoffMs = maxBackoffMs; }

signals:
    void changed();
    void approved(const QString &deviceId, bool canApprove);

private:
    void setState(State s, const QString &err = {});
    void schedulePoll(int ms);
    void poll();
    void onPoll(const GwReply &r);
    void backoff(int retryAfterSec = 0);
    GatewayApi *m_api;
    DeviceIdentity *m_identity;
    QTimer m_pollTimer, m_expiryTimer;
    State m_state = State::Idle;
    QString m_userCode, m_fingerprint, m_deviceId, m_error;
    qint64 m_expiresAt = 0;       // local epoch seconds
    bool m_resumed = false, m_canApprove = false, m_claiming = false, m_polling = false, m_clockRetried = false;
    int m_nonceRetries = 0;   // replayed_nonce / bad_nonce answers retried at once (at most two in a row)
    int m_pollMs = 3000, m_maxBackoffMs = 30000, m_failures = 0, m_gen = 0;
};

} // namespace abp
