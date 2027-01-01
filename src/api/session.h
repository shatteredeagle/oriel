// SPDX-License-Identifier: MIT
#pragma once
#include "abs_client.h"
#include "gateway_manager.h"
#include "request_gate.h"
#include "server_probe.h"
#include "token_store.h"
#include <QSettings>

namespace abp {

// Login state for the UI. Server URL and username are kept in QSettings (not secret);
// the token only ever goes to the ITokenStore (OS keychain).
class Session : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString serverUrl READ serverUrl NOTIFY changed)
    Q_PROPERTY(QString username READ username NOTIFY changed)
    Q_PROPERTY(bool loggedIn READ loggedIn NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool ready READ ready NOTIFY changed)   // restore() has decided signed in or not (false while the keychain/gateway are read)
    // Remote access (Cloudflare Access service token, docs/remote-access.md): a device-wide credential in the secure store.
    Q_PROPERTY(bool remoteAccessConfigured READ remoteAccessConfigured NOTIFY accessChanged)
    Q_PROPERTY(QString remoteAccessHint READ remoteAccessHint NOTIFY accessChanged)       // last 4 of the id, "" when none
    Q_PROPERTY(bool remoteAccessBlocked READ remoteAccessBlocked NOTIFY accessChanged)    // the gateway refused our last request
    Q_PROPERTY(QString remoteAccessError READ remoteAccessError NOTIFY accessChanged)     // why the last save was refused, "" if fine
    // Oriel gateway mode (docs/remote-access.md): the whole situation as one JSON document (see GatewayManager::json), for the UI.
    Q_PROPERTY(QString gatewayJson READ gatewayJson NOTIFY gatewayChanged)
    // What is at the address typed on step 1 of the phone sign-in (ServerProbe): JSON {state, address, host, origin, message}, state is
    // idle | checking | direct | gateway | refused | notabs | unreachable. A confirmed gateway also starts the pairing request.
    Q_PROPERTY(QString probeJson READ probeJson NOTIFY probeChanged)
public:
    // Takes none of the pointers' ownership unless they are null (then defaults are created as children).
    explicit Session(QObject *parent = nullptr, AbsClient *client = nullptr, ITokenStore *store = nullptr,
                     QSettings *settings = nullptr);

    QString serverUrl() const { return m_serverUrl; }
    QString username() const { return m_username; }
    bool loggedIn() const { return m_loggedIn; }
    QString error() const { return m_error; }
    bool busy() const { return m_busy; }
    bool ready() const { return m_ready; }
    AbsClient *client() const { return m_client; }
    bool remoteAccessConfigured() const { return RequestGate::instance().hasAccess(); }
    QString remoteAccessHint() const { return RequestGate::instance().access().idTail(); }
    bool remoteAccessBlocked() const { return RequestGate::instance().blocked(); }
    QString remoteAccessError() const { return m_accessError; }
    // `idOrToken` is the Client ID, or a pasted "<id>:<secret>" / "oriel-access://<base64>" when `secret` is empty.
    Q_INVOKABLE void setRemoteAccess(const QString &idOrToken, const QString &secret = {});
    Q_INVOKABLE void clearRemoteAccess();

    QString probeJson() const { return m_probeJson; }
    Q_INVOKABLE void probeServer(const QString &address);
    Q_INVOKABLE void probeReset();
    static QString normalizedAddress(const QString &typed);   // adds https://, drops user:password@, query, fragment and a trailing slash

    QString gatewayJson() const { return m_gateway->json(); }
    GatewayManager *gateway() const { return m_gateway; }
    Q_INVOKABLE void gatewayRequestAccess(const QString &gatewayUrl) { m_gateway->requestAccess(gatewayUrl); }
    Q_INVOKABLE void gatewayCancel() { m_gateway->cancel(); }
    Q_INVOKABLE void gatewayClaim(const QString &code) { m_gateway->claim(code); }
    Q_INVOKABLE void gatewayForget() { m_gateway->forget(); }
    Q_INVOKABLE void gatewayRetry() { m_gateway->retry(); }   // Try again: re-read the key store / ask the gateway for a session now
    // Invites (docs/remote-access.md): the password is held in memory by the gateway manager until the account exists, then used for the sign-in.
    Q_INVOKABLE void gatewayRedeemInvite(const QString &gatewayUrl, const QString &token, const QString &password) { m_gateway->redeemInvite(gatewayUrl, token, password); }
    Q_INVOKABLE void gatewayInvitePassword(const QString &password) { m_gateway->setInvitePassword(password); }
    Q_INVOKABLE void gatewayInviteRetry() { m_gateway->retryInviteFinish(); }
    Q_INVOKABLE void gatewayRefetchCredentials() { m_gateway->refetchCredentials(); }
    Q_INVOKABLE void gatewayApprove(const QString &linkOrId, const QString &code) { m_gateway->approveDevice(linkOrId, code); }
    Q_INVOKABLE void gatewayRefreshDevices() { m_gateway->refreshDevices(); }
    Q_INVOKABLE void gatewayDeny(const QString &deviceId) { m_gateway->denyDevice(deviceId); }
    Q_INVOKABLE void gatewayRevoke(const QString &deviceId) { m_gateway->revokeDevice(deviceId); }

    Q_INVOKABLE void login(const QString &url, const QString &user, const QString &password);
    Q_INVOKABLE void logout();
    Q_INVOKABLE void restore();
    // The user chose "Sign in" while the saved session is still being restored (R3U-9): drop the restore (its answers are ignored), clear
    // the busy state and show the sign-in form, filled in with the saved address and user. Does nothing once a session is established.
    Q_INVOKABLE void cancelRestore();
    void setStoreRetryBaseMs(int ms) { m_storeRetryMs = ms; }   // test seam

signals:
    void changed();
    void accessChanged();
    void gatewayChanged();
    void probeChanged();
    // The running session ended on Audiobookshelf's say-so (revoked token, refresh refused). Emitted before the state changes so the
    // player can pause with the queue and stored data intact.
    void sessionExpired();
    void loggingOut();   // emitted just before the token is dropped

private:
    void onRequestFailed(const QString &op, bool authFailed);
    void set(bool loggedIn, bool busy, const QString &error);
    void loadAccess(std::function<void()> then);
    void restoreWithAccess();
    void bindAccessTo(const QString &host);
    static QString accessAccount() { return QStringLiteral("oriel:cf-access"); }
    static QString account(const QString &url, const QString &user) { return user + QLatin1Char('@') + url; }

    AbsClient *m_client;
    GatewayManager *m_gateway = nullptr;
    ITokenStore *m_store;
    ServerProbe *m_probe = nullptr;
    QString m_probeJson;
    void setProbe(const QString &state, const ProbeResult &r = {});
    QSettings *m_settings;
    QString m_serverUrl, m_username, m_error, m_accessError;
    bool m_loggedIn = false, m_busy = false, m_ready = false;
    bool m_accessFresh = false;   // the service token was entered this run and no sign-in has succeeded since
    int m_storeRetryMs = 2000;
    int m_storeRetries = 0;   // automatic re-reads of an unreadable token store during restore
    int m_gen = 0;   // invalidates callbacks from an older login/restore
};

} // namespace abp
