// SPDX-License-Identifier: MIT
// "Connect through the Oriel gateway": the one object the app (Session, the UI) talks to. It owns the device identity, the pairing
// client and the session keeper, remembers which gateway this device belongs to, and describes the whole situation as one JSON
// document (json()) so the same text crosses the phone's core/UI process split unchanged.
//
// Stored: settings gateway/url, gateway/deviceId, gateway/canApprove, and while a request is open gateway/pending (url, device id, key
// fingerprint, expiry; not secret: an app restart resumes it through /pair/start's idempotency and shows the same code); the private key in the key store
// (Android Keystore, or the OS keychain through ITokenStore). Never stored: the session token (memory only, in RequestGate).
#pragma once
#include "device_identity.h"
#include "gateway_api.h"
#include "gateway_session.h"
#include "pairing_client.h"
#include <QObject>
#include <QSettings>
#include <QTimer>
#include <functional>
#include <memory>

namespace abp {

class GatewayManager : public QObject {
    Q_OBJECT
public:
    GatewayManager(ITokenStore *tokens, QSettings *settings, QNetworkAccessManager *nam, QObject *parent = nullptr);

    // Tests may swap the key store before restore().
    void setKeyStore(std::unique_ptr<IKeyStore> ks);
    // Loads the key and, for a paired device, starts the session; `then` runs once the first session attempt has answered (or after ~4 s).
    void restore(std::function<void()> then);
    // The user's "Try again" (and the app coming to the foreground): when the key store could not be read, read it now; when the
    // session said Revoked / is offline, ask the gateway again. A pairing is never dropped by this.
    void retry();

    bool paired() const { return !m_deviceId.isEmpty(); }
    QString gatewayUrl() const { return m_url; }
    bool canApprove() const { return paired() && m_canApprove; }
    // The first Sign In at a gateway address met the Worker's `no_session` refusal: start the pairing request there, unless the device is
    // paired or a request is already running (the user already pressed Sign In; no second tap).
    void requestAccessFromRefusal(const QString &gatewayUrl);
    QString json() const;

    void requestAccess(const QString &gatewayUrl);
    void cancel();                                // stop an open request (before approval)
    void claim(const QString &code);              // first device: one-time code from `npm run claim`
    void forget();                                // leave gateway mode: forget the device and delete the key
    void approveDevice(const QString &linkOrDeviceId, const QString &code);   // device-signed approval of a new device
    // For a device with canApprove (device-signed): the open requests and the approved/revoked devices, deny, revoke. Results land in json().
    void refreshDevices();
    void denyDevice(const QString &deviceId);
    void revokeDevice(const QString &deviceId);   // never this device itself (the gateway refuses it too)

    // "oriel-gateway://pair?u=<gateway url>&d=<device id>": the pairing link (carries no secret).
    static QString pairingLink(const QString &gatewayUrl, const QString &deviceId);
    static bool parsePairingLink(const QString &text, QString *gatewayUrl, QString *deviceId);
    static QString normalizeGatewayUrl(const QString &text, QString *error = nullptr);
    static QString normalizeUserCode(const QString &text);

    PairingClient *pairing() const { return m_pairing; }
    GatewaySession *session() const { return m_session; }
    GatewayApi *api() const { return m_api; }
    DeviceIdentity *identity() const { return m_identity.get(); }

signals:
    void profileReceived(const QString &bookbridgeUrl, const QString &bookbridgeUser, const QString &bookbridgeLanUrl);   // the gateway's owner profile, forwarded from the session
    void changed();

private:
    void build();
    void startRequest(const QString &url);
    static QString deviceLabel();
    void onApproved(const QString &deviceId, bool canApprove);
    void syncPendingRecord();
    void resumePending(bool keyExists);
    void loadKey(const std::function<void()> &once);
    void startSessionFor(const std::function<void()> &once);
    void scheduleStoreRetry();
    void manage(const QString &what, const std::function<DeviceIdentity::Signed()> &sign,
                const std::function<void(const DeviceIdentity::Signed &, GatewayApi::Reply)> &call, const std::function<void(const GwReply &)> &ok);
    void setCanApprove(bool b);
    QString phase() const;
    ITokenStore *m_tokens;
    QSettings *m_settings;
    GatewayApi *m_api;
    std::unique_ptr<DeviceIdentity> m_identity;
    PairingClient *m_pairing;
    GatewaySession *m_session;
    QTimer m_tick, m_storeTimer;
    bool m_storeWait = false;     // the key store could not be read: the pairing is kept, reading is retried (phase "storeWait")
    int m_storeRetries = 0;
    QString m_storeError;
    std::function<void()> m_restoreDone = [] {};   // restore()'s continuation, kept so a later successful retry can still release it
    QString m_url, m_deviceId, m_pendingUrl, m_approveMsg, m_approveTarget;
    bool m_canApprove = false, m_approveBusy = false, m_approveOk = false, m_keyBusy = false, m_listBusy = false, m_devicesLoaded = false, m_devicesMsgIsError = false;
    QJsonArray m_pendingRows, m_deviceRows;
    QString m_devicesMsg, m_savedPendingId;
    QString m_keyError;
};

} // namespace abp
