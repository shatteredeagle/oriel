// SPDX-License-Identifier: MIT
#include "gateway_manager.h"
#include "request_gate.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSysInfo>
#include <QUrlQuery>
#ifdef Q_OS_ANDROID
#include <QJniObject>
#endif

namespace abp {

GatewayManager::GatewayManager(ITokenStore *tokens, QSettings *settings, QNetworkAccessManager *nam, QObject *parent)
    : QObject(parent), m_tokens(tokens), m_settings(settings), m_api(new GatewayApi(nam, this)),
      m_identity(std::make_unique<DeviceIdentity>(makeDefaultKeyStore(tokens)))
{
    m_url = m_settings->value(QStringLiteral("gateway/url")).toString();
    m_deviceId = m_settings->value(QStringLiteral("gateway/deviceId")).toString();
    m_canApprove = m_settings->value(QStringLiteral("gateway/canApprove")).toBool();
    { // an approved invite device that has not finished yet (the password is never stored: it is asked for again)
        const QJsonObject io = QJsonDocument::fromJson(m_settings->value(QStringLiteral("gateway/invite")).toString().toUtf8()).object();
        if (!m_deviceId.isEmpty() && !io.isEmpty()) { m_inviteActive = true; m_inviteUser = io.value(QStringLiteral("user")).toString(); }
    }
    m_storeTimer.setSingleShot(true);
    connect(&m_storeTimer, &QTimer::timeout, this, [this] { if (m_storeWait) loadKey(m_restoreDone); });
    m_tick.setInterval(1000);
    connect(&m_tick, &QTimer::timeout, this, [this] { if (m_pairing->state() == PairingClient::State::Waiting) emit changed(); });
    build();
}

void GatewayManager::build()
{
    m_pairing = new PairingClient(m_api, m_identity.get(), this);
    m_session = new GatewaySession(m_api, m_identity.get(), this);
    connect(m_pairing, &PairingClient::changed, this, &GatewayManager::changed);
    connect(m_pairing, &PairingClient::changed, this, &GatewayManager::syncPendingRecord);
    connect(m_pairing, &PairingClient::approved, this, &GatewayManager::onApproved);
    connect(m_session, &GatewaySession::changed, this, &GatewayManager::changed);
    connect(m_session, &GatewaySession::profileReceived, this, &GatewayManager::profileReceived);
    connect(m_session, &GatewaySession::sessionRefreshed, this, [this] {   // an admin-approved device learns its privilege here, when the gateway says so
        if (m_session->canApproveKnown() && m_session->canApprove() != m_canApprove) setCanApprove(m_session->canApprove());
        else if (canApprove()) refreshDevices();   // a fresh session: refresh what the owner may have changed meanwhile
        if (m_resultReady) m_sessionAfterFinish = true;   // a session fetched after the account exists is a full one
        completeInvite();                          // an invite waiting for the gateway session to sign in
    });
    connect(m_pairing, &PairingClient::changed, this, [this] {
        if (m_pairing->state() == PairingClient::State::Waiting) m_tick.start(); else m_tick.stop();
    });
}

void GatewayManager::setKeyStore(std::unique_ptr<IKeyStore> ks)
{
    delete m_pairing;
    delete m_session;
    m_identity = std::make_unique<DeviceIdentity>(std::move(ks));
    build();
}

void GatewayManager::restore(std::function<void()> then)
{
    auto done = std::make_shared<std::function<void()>>(std::move(then));
    auto once = [done] { if (*done) { auto f = std::move(*done); *done = nullptr; f(); } };
    m_restoreDone = once;
    loadKey(once);
}

// Reads the key and acts on the three outcomes. Only Absent may drop a pairing: an Error means "cannot tell right now" (a locked
// wallet, the Secret Service not up yet, a busy Keystore), so the pairing and the key stay and the read is retried with backoff
// (and by retry(): the Try again button, the app coming to the foreground).
void GatewayManager::loadKey(const std::function<void()> &once)
{
    m_identity->keys()->load([this, once](KeyLoad st, const QString &err) {
        if (st == KeyLoad::Error) {
            m_storeWait = true;
            m_storeError = err;
            scheduleStoreRetry();
            emit changed();
            once();   // do not hold the app back: it starts, and the gateway panel says what is going on
            return;
        }
        const bool wasWaiting = m_storeWait;
        m_storeWait = false;
        m_storeRetries = 0;
        m_storeError.clear();
        const bool exists = st == KeyLoad::Present;
        qInfo("gateway: restore: %s, device key %s", paired() ? "paired" : "not paired", exists ? "present" : "missing");
        if (!paired()) { resumePending(exists); if (wasWaiting) emit changed(); once(); return; }
        if (!exists) {   // paired, but the key is really gone (restore on another device, keystore reset): the old approval is useless
            m_keyError = tr("This device's key is gone. Request access again.");
            m_settings->remove(QStringLiteral("gateway/deviceId"));
            m_deviceId.clear();
            clearInvite();
            emit changed();
            once();
            return;
        }
        startSessionFor(once);
        if (wasWaiting) emit changed();
    });
}

void GatewayManager::startSessionFor(const std::function<void()> &once)
{
    const QUrl u(m_url);
    RequestGate::instance().setGatewayHost(u.host(), u.scheme(), u.port(-1));
    // both connections only exist to release the app once; drop them when that happened (restore() must not leave a listener behind)
    struct Conns { QMetaObject::Connection first, second; bool logged = false; };
    auto conns = std::make_shared<Conns>();
    auto finish = [this, conns, once] {
        QObject::disconnect(conns->first); QObject::disconnect(conns->second);
        if (!conns->logged) { conns->logged = true; qInfo("gateway: restore: session %s, continuing", qPrintable(GatewaySession::stateName(m_session->state()))); }
        once();
    };
    conns->first = connect(m_session, &GatewaySession::sessionRefreshed, this, finish, Qt::SingleShotConnection);
    conns->second = connect(m_session, &GatewaySession::changed, this, [this, finish] {
        if (m_session->state() != GatewaySession::State::Fetching) finish();   // answered, or failed: do not hold the app back
    });
    QTimer::singleShot(4000, this, finish);
    m_session->start(u, m_deviceId);
}

void GatewayManager::scheduleStoreRetry()
{
    // 2 s, 4 s, 8 s ... capped at 60 s: a wallet the user unlocks a minute later is found without hammering the Secret Service.
    int ms = 2000;
    for (int i = 0; i < m_storeRetries && ms < 60000; ++i) ms *= 2;
    ++m_storeRetries;
    m_storeTimer.start(qMin(ms, 60000));
}

void GatewayManager::retry()
{
    if (m_storeWait) {
        m_storeTimer.stop();
        loadKey(m_restoreDone);
        return;
    }
    if (paired()) m_session->retryNow();
}

// An open request survives an app restart: /pair/start answers the same key with the same code while it is pending (200, resumed).
void GatewayManager::resumePending(bool keyExists)
{
    const QString raw = m_settings->value(QStringLiteral("gateway/pending")).toString();
    if (raw.isEmpty()) return;
    const QJsonObject o = QJsonDocument::fromJson(raw.toUtf8()).object();
    const QString url = o.value(QStringLiteral("url")).toString();
    const qint64 exp = qint64(o.value(QStringLiteral("expiresAt")).toDouble());
    const bool usable = keyExists && !url.isEmpty() && exp > QDateTime::currentSecsSinceEpoch() + 5 &&
                        o.value(QStringLiteral("fingerprint")).toString() == m_identity->fingerprint();   // the key behind the request is the one we hold
    m_savedPendingId = o.value(QStringLiteral("deviceId")).toString();
    if (!usable) { m_settings->remove(QStringLiteral("gateway/pending")); m_savedPendingId.clear(); return; }
    if (o.value(QStringLiteral("invite")).toBool()) {   // redeemed, waiting for the owner: poll again with the same device id (the token is long gone)
        m_pendingUrl = url;
        m_inviteActive = true;
        m_inviteUser = o.value(QStringLiteral("user")).toString();
        m_pairing->resumeInvite(QUrl(url), m_savedPendingId, exp, m_inviteUser);
        return;
    }
    startRequest(url);
}

void GatewayManager::syncPendingRecord()
{
    switch (m_pairing->state()) {
    case PairingClient::State::Waiting:
        if (paired() || m_pairing->deviceId() == m_savedPendingId) return;
        m_savedPendingId = m_pairing->deviceId();
        m_settings->setValue(QStringLiteral("gateway/pending"), QString::fromUtf8(QJsonDocument(QJsonObject{
            {"url", m_pendingUrl}, {"deviceId", m_savedPendingId}, {"fingerprint", m_identity->fingerprint()}, {"expiresAt", double(m_pairing->expiresAt())},
            {"invite", m_pairing->invite()}, {"user", m_pairing->inviteUser()}}).toJson(QJsonDocument::Compact)));
        m_settings->sync();
        return;
    case PairingClient::State::Starting: return;   // a resumed request keeps its record until the answer
    default:
        if (m_savedPendingId.isEmpty() && !m_settings->contains(QStringLiteral("gateway/pending"))) return;
        m_savedPendingId.clear();
        m_settings->remove(QStringLiteral("gateway/pending"));
        m_settings->sync();
    }
}

void GatewayManager::setCanApprove(bool b)
{
    m_canApprove = b;
    m_settings->setValue(QStringLiteral("gateway/canApprove"), b);
    if (b) refreshDevices();
    else { m_pendingRows = {}; m_deviceRows = {}; m_devicesLoaded = false; m_devicesMsg.clear(); }
    emit changed();
}

// One device-signed management call: sign now (the actor's clock follows the gateway's), send, and on an `approver_not_allowed` drop the privilege.
void GatewayManager::manage(const QString &, const std::function<DeviceIdentity::Signed()> &sign,
                            const std::function<void(const DeviceIdentity::Signed &, GatewayApi::Reply)> &call, const std::function<void(const GwReply &)> &ok)
{
    if (!canApprove()) return;
    const auto s = sign();
    if (!s.ok) { m_devicesMsg = tr("Could not sign with the device key."); m_listBusy = false; emit changed(); return; }
    m_api->setBaseUrl(QUrl(m_url));
    call(s, [this, ok](const GwReply &r) {
        if (r.ok) { ok(r); return; }
        if (r.error == QLatin1String("approver_not_allowed")) { setCanApprove(false); return; }
        m_devicesMsg = GatewayApi::describe(r);
        m_devicesMsgIsError = true;
        m_listBusy = false;
        emit changed();
    });
}

void GatewayManager::refreshDevices()
{
    if (!canApprove() || m_listBusy) return;
    m_listBusy = true;
    manage({}, [this] { return m_identity->signListPending(m_deviceId, m_api->serverNow()); },
           [this](const DeviceIdentity::Signed &s, GatewayApi::Reply cb) { m_api->listPending(m_deviceId, s, cb); },
           [this](const GwReply &r) {
               m_pendingRows = GatewayApi::parseRows(r, "pending");
               manage({}, [this] { return m_identity->signListDevices(m_deviceId, m_api->serverNow()); },
                      [this](const DeviceIdentity::Signed &s, GatewayApi::Reply cb) { m_api->listDevices(m_deviceId, s, cb); },
                      [this](const GwReply &r2) {
                          m_deviceRows = GatewayApi::parseRows(r2, "devices");
                          m_devicesLoaded = true;
                          m_listBusy = false;
                          if (m_devicesMsgIsError) { m_devicesMsg.clear(); m_devicesMsgIsError = false; }   // a note about an action stays; an old error goes
                          emit changed();
                      });
           });
}

void GatewayManager::denyDevice(const QString &id)
{
    if (!canApprove() || id.isEmpty()) return;
    manage({}, [this, id] { return m_identity->signDeny(m_deviceId, id, m_api->serverNow()); },
           [this, id](const DeviceIdentity::Signed &s, GatewayApi::Reply cb) { m_api->deny(m_deviceId, id, s, cb); },
           [this](const GwReply &) { m_devicesMsg = tr("Request denied."); m_devicesMsgIsError = false; m_listBusy = false; refreshDevices(); });
}

void GatewayManager::revokeDevice(const QString &id)
{
    if (!canApprove() || id.isEmpty()) return;
    if (id == m_deviceId) { m_devicesMsg = GatewayApi::describe([] { GwReply r; r.error = QStringLiteral("cannot_revoke_self"); return r; }()); m_devicesMsgIsError = true; emit changed(); return; }
    manage({}, [this, id] { return m_identity->signRevoke(m_deviceId, id, m_api->serverNow()); },
           [this, id](const DeviceIdentity::Signed &s, GatewayApi::Reply cb) { m_api->revoke(m_deviceId, id, s, cb); },
           [this](const GwReply &) { m_devicesMsg = tr("Device revoked."); m_devicesMsgIsError = false; m_listBusy = false; refreshDevices(); });
}

QString GatewayManager::normalizeGatewayUrl(const QString &text, QString *error)
{
    QString u = text.trimmed();
    if (u.isEmpty()) { if (error) *error = tr("Enter the gateway address (for example https://oriel.example.com)."); return {}; }
    if (!u.contains(QStringLiteral("://"))) u.prepend(QStringLiteral("https://"));
    QUrl q(u);
    if (!q.isValid() || q.host().isEmpty() || (q.scheme() != QLatin1String("https") && q.scheme() != QLatin1String("http"))) {
        if (error) *error = tr("That is not a valid gateway address.");
        return {};
    }
    if (q.scheme() == QLatin1String("http")) {   // a session in clear text only on this machine or the local network
        QHostAddress ip;
        const QString h = q.host();
        const bool local = h == QLatin1String("localhost") || h.endsWith(QLatin1String(".local")) ||
                           (ip.setAddress(h) && (ip.isLoopback() || ip.isInSubnet(QHostAddress(QStringLiteral("10.0.0.0")), 8) ||
                                                 ip.isInSubnet(QHostAddress(QStringLiteral("192.168.0.0")), 16) || ip.isInSubnet(QHostAddress(QStringLiteral("172.16.0.0")), 12)));
        if (!local) { if (error) *error = tr("Use https:// for the gateway. Plain http would expose the session."); return {}; }
    }
    q.setUserInfo({});
    q.setQuery(QString());
    q.setFragment({});
    QString out = q.toString(QUrl::FullyEncoded);
    while (out.endsWith(QLatin1Char('/'))) out.chop(1);
    return out;
}

QString GatewayManager::normalizeUserCode(const QString &text)
{
    QString c;
    for (QChar ch : text.toUpper()) if (ch.isLetterOrNumber()) c.append(ch);
    return c.size() == 8 ? c.left(4) + QLatin1Char('-') + c.mid(4) : text.trimmed().toUpper();
}

QString GatewayManager::pairingLink(const QString &gatewayUrl, const QString &deviceId)
{
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("u"), gatewayUrl);
    q.addQueryItem(QStringLiteral("d"), deviceId);
    return QStringLiteral("oriel-gateway://pair?") + q.toString(QUrl::FullyEncoded);
}

bool GatewayManager::parsePairingLink(const QString &textIn, QString *url, QString *deviceId)
{
    const QString text = textIn.trimmed();
    static const QString kScheme = QStringLiteral("oriel-gateway://pair?");
    if (text.startsWith(kScheme, Qt::CaseInsensitive)) {
        const QUrlQuery q(text.mid(kScheme.size()));
        const QString d = q.queryItemValue(QStringLiteral("d"), QUrl::FullyDecoded);
        if (!d.startsWith(QLatin1String("dev_")) || d.size() > 40) return false;
        *url = q.queryItemValue(QStringLiteral("u"), QUrl::FullyDecoded);
        *deviceId = d;
        return true;
    }
    if (text.startsWith(QLatin1String("dev_")) && text.size() <= 40 && !text.contains(QLatin1Char(' '))) {
        url->clear();
        *deviceId = text;
        return true;
    }
    return false;
}

void GatewayManager::requestAccess(const QString &gatewayUrl)
{
    QString err;
    const QString url = normalizeGatewayUrl(gatewayUrl, &err);
    if (url.isEmpty()) {
        m_keyError = err;
        emit changed();
        return;
    }
    m_keyError.clear();
    if (m_storeWait) {   // the store cannot be read: a new key would overwrite one that is probably still there
        m_keyError = tr("Waiting for the password store. Try again once it is available.");
        emit changed();
        return;
    }
    if (paired()) forget();   // a new request replaces the old pairing (and its key)
    if (m_identity->ready()) { startRequest(url); return; }
    m_keyBusy = true;
    emit changed();
    m_identity->keys()->generate([this, url](const QString &e) {
        m_keyBusy = false;
        if (!e.isEmpty() && !m_identity->ready()) { m_keyError = tr("Could not create the device key: %1").arg(e); emit changed(); return; }
        if (!e.isEmpty()) m_keyError = tr("The key could not be saved to the secure store, so this request only works until the app is closed.");
        startRequest(url);
    });
}

void GatewayManager::requestAccessFromRefusal(const QString &gatewayUrl)
{
    using S = PairingClient::State;
    const S st = m_pairing->state();
    if (paired() || m_keyBusy || st == S::Starting || st == S::Waiting || st == S::Approved) return;
    requestAccess(gatewayUrl);
}

// A name the owner can recognise on the admin page. Android reports the host name "localhost", so use the phone model there.
QString GatewayManager::deviceLabel()
{
    QString host = QSysInfo::machineHostName().trimmed();
#ifdef Q_OS_ANDROID
    const QString model = QJniObject::getStaticObjectField<jstring>("android/os/Build", "MODEL").toString().trimmed();
    if (!model.isEmpty()) host = model;
#endif
    if (host.isEmpty() || host == QLatin1String("localhost")) host = QSysInfo::prettyProductName();
    return host.left(40);
}

void GatewayManager::startRequest(const QString &url)
{
    m_pendingUrl = url;
    const QString name = tr("Oriel on %1").arg(deviceLabel());
    const QString version = QCoreApplication::applicationVersion().isEmpty() ? QStringLiteral("dev") : QCoreApplication::applicationVersion();
    m_pairing->start(QUrl(url), name, QSysInfo::productType(), version);
}

void GatewayManager::cancel()
{
    m_invitePassword.clear();
    if (!paired()) { m_inviteActive = false; m_inviteUser.clear(); }
    m_pairing->cancel();
    m_pendingUrl.clear();
    m_keyError.clear();
}

void GatewayManager::claim(const QString &code) { m_pairing->claim(code); }

void GatewayManager::onApproved(const QString &deviceId, bool canApprove)
{
    m_deviceId = deviceId;
    m_url = m_pendingUrl;
    m_canApprove = canApprove;
    m_settings->setValue(QStringLiteral("gateway/url"), m_url);
    m_settings->setValue(QStringLiteral("gateway/deviceId"), m_deviceId);
    m_settings->setValue(QStringLiteral("gateway/canApprove"), m_canApprove);
    m_settings->remove(QStringLiteral("gateway/pending"));
    m_savedPendingId.clear();
    if (m_pairing->invite()) {   // approved, but the account is created only at /invite/finish: remember that it is still to do (no secret in it)
        m_inviteActive = true;
        m_inviteUser = m_pairing->inviteUser();
        m_settings->setValue(QStringLiteral("gateway/invite"), QString::fromUtf8(QJsonDocument(QJsonObject{{"user", m_inviteUser}}).toJson(QJsonDocument::Compact)));
    }
    m_settings->sync();
    m_session->start(QUrl(m_url), m_deviceId);
    if (m_canApprove) refreshDevices();
    emit changed();
    if (m_inviteActive && !m_invitePassword.isEmpty()) inviteFinish();
}

void GatewayManager::forget()
{
    m_storeTimer.stop();
    m_storeWait = false;
    m_storeError.clear();
    m_pairing->cancel();
    m_session->stop();
    m_settings->remove(QStringLiteral("gateway/deviceId"));
    m_settings->remove(QStringLiteral("gateway/url"));
    m_settings->remove(QStringLiteral("gateway/canApprove"));
    m_settings->remove(QStringLiteral("gateway/pending"));
    m_savedPendingId.clear();
    clearInvite();
    m_pendingRows = {};
    m_deviceRows = {};
    m_devicesLoaded = false;
    m_devicesMsg.clear();
    m_settings->sync();
    m_deviceId.clear();
    m_url.clear();
    m_pendingUrl.clear();
    m_canApprove = false;
    m_approveMsg.clear();
    m_keyError.clear();
    m_identity->keys()->remove([](const QString &) {});
    emit changed();
}

void GatewayManager::approveDevice(const QString &linkOrId, const QString &codeIn)
{
    m_approveOk = false;
    QString url, target;
    if (!canApprove()) { m_approveMsg = tr("This device is not allowed to approve other devices."); emit changed(); return; }
    if (!parsePairingLink(linkOrId, &url, &target)) { m_approveMsg = tr("Choose the waiting device in the list, then enter its code."); emit changed(); return; }
    if (!url.isEmpty()) {
        const QUrl a(url), b(m_url);
        if (a.host().toLower() != b.host().toLower()) { m_approveMsg = tr("That device is asking a different gateway."); emit changed(); return; }
    }
    const QString code = normalizeUserCode(codeIn);
    if (code.size() != 9) { m_approveMsg = tr("Enter the 8-character code shown on the other device."); emit changed(); return; }
    const auto s = m_identity->signApprove(m_deviceId, target, code, m_api->serverNow());
    if (!s.ok) { m_approveMsg = tr("Could not sign with the device key."); emit changed(); return; }
    m_approveBusy = true;
    m_approveMsg.clear();
    m_approveTarget = target;
    m_api->setBaseUrl(QUrl(m_url));
    emit changed();
    m_api->approve(m_deviceId, target, code, s, [this](const GwReply &r) {
        m_approveBusy = false;
        m_approveOk = r.ok;
        if (r.ok) { m_approveMsg = tr("Approved. The other device is now connected (key %1).").arg(r.str("fingerprint")); m_devicesMsg.clear(); m_devicesMsgIsError = false; refreshDevices(); }
        else if (r.error == QLatin1String("wrong_code")) { const int left = r.body.value(QStringLiteral("attemptsLeft")).toInt(); m_approveMsg = left == 1 ? tr("That code does not match. 1 attempt left.") : tr("That code does not match. %1 attempts left.").arg(left); }
        else m_approveMsg = GatewayApi::describe(r);
        emit changed();
    });
}

QString GatewayManager::phase() const
{
    if (m_storeWait) return QStringLiteral("storeWait");   // paired or not: nothing is decided until the key store can be read
    if (paired()) {
        switch (m_session->state()) {
        case GatewaySession::State::Active: return QStringLiteral("approved");
        case GatewaySession::State::Revoked: return QStringLiteral("revoked");
        case GatewaySession::State::Offline: return QStringLiteral("offline");
        case GatewaySession::State::Pending: return QStringLiteral("waiting");
        case GatewaySession::State::Error: return QStringLiteral("error");
        default: return QStringLiteral("connecting");
        }
    }
    if (m_keyBusy) return QStringLiteral("starting");
    switch (m_pairing->state()) {
    case PairingClient::State::Idle: return m_keyError.isEmpty() ? QStringLiteral("none") : QStringLiteral("error");
    case PairingClient::State::Starting: return QStringLiteral("starting");
    case PairingClient::State::Waiting: return QStringLiteral("waiting");
    case PairingClient::State::Approved: return QStringLiteral("connecting");
    case PairingClient::State::Denied: return QStringLiteral("denied");
    case PairingClient::State::Expired: return QStringLiteral("expired");
    case PairingClient::State::Revoked: return QStringLiteral("revoked");
    case PairingClient::State::Failed: return QStringLiteral("error");
    }
    return QStringLiteral("none");
}

QString GatewayManager::json() const
{
    const QString ph = phase();
    QJsonObject o;
    o["phase"] = ph;
    o["paired"] = paired();
    o["url"] = paired() ? m_url : m_pendingUrl;
    o["keyKind"] = m_identity->keys()->kind();
    o["canApprove"] = canApprove();
    const bool pairingOpen = !paired() && (m_pairing->state() == PairingClient::State::Waiting);
    o["userCode"] = pairingOpen ? m_pairing->userCode() : QString();
    o["fingerprint"] = paired() || pairingOpen ? m_identity->fingerprint() : QString();
    o["deviceId"] = paired() ? m_deviceId : m_pairing->deviceId();
    o["secondsLeft"] = pairingOpen ? m_pairing->secondsLeft() : 0;
    o["claiming"] = m_pairing->claiming();
    o["claimable"] = pairingOpen && !m_pairing->invite();
    QString message = !m_keyError.isEmpty() ? m_keyError : m_pairing->error();
    if (paired() && !m_session->error().isEmpty()) message = m_session->error();
    if (m_storeWait) message = tr("Waiting for the password store. Your pairing is kept; Oriel tries again by itself.");
    o["canRetry"] = m_storeWait || (paired() && (m_session->state() == GatewaySession::State::Revoked || m_session->state() == GatewaySession::State::Offline ||
                                                  m_session->state() == GatewaySession::State::Error));
    o["message"] = message;
    if (pairingOpen && !m_pairing->invite()) {
        o["qrText"] = pairingLink(m_pendingUrl, m_pairing->deviceId());   // not shown; kept for tests and approveDevice()
    }
    if (paired()) o["link"] = pairingLink(m_url, m_deviceId);
    o["resumed"] = pairingOpen && m_pairing->resumed() && !m_pairing->invite();
    if (canApprove()) {
        QJsonArray devs;
        for (const QJsonValue &v : m_deviceRows) { QJsonObject d = v.toObject(); d["self"] = d.value("deviceId").toString() == m_deviceId; devs.append(d); }
        o["pending"] = m_pendingRows;
        o["devices"] = devs;
        o["devicesBusy"] = m_listBusy;
        o["devicesLoaded"] = m_devicesLoaded;
        o["devicesMessage"] = m_devicesMsg;
    }
    if (m_inviteActive || (!paired() && m_pairing->invite())) o["invite"] = inviteJson();
    if (paired() || m_credBusy || !m_credMsg.isEmpty()) o["cred"] = QJsonObject{{"busy", m_credBusy}, {"ok", m_credOk}, {"message", m_credMsg}};
    o["approveBusy"] = m_approveBusy;
    o["approveOk"] = m_approveOk;
    o["approveMessage"] = m_approveMsg;
    return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
}

// ---------------------------------------------------------------------------------------------------------------- invites

bool GatewayManager::validInvitePassword(const QString &pw)
{
    if (pw.size() < 8 || pw.size() > 200) return false;
    for (QChar c : pw) if (c.unicode() < 0x20 || c.unicode() == 0x7f) return false;
    return true;
}

void GatewayManager::clearInvite()
{
    m_inviteActive = false;
    m_finishBusy = false;
    m_resultReady = false;
    m_sessionAfterFinish = false;
    m_finishError.clear();
    m_finishRetryable = true;
    m_inviteUser.clear();
    m_invitePassword.clear();
    m_result = {};
    m_settings->remove(QStringLiteral("gateway/invite"));
}

void GatewayManager::redeemInvite(const QString &gatewayUrl, const QString &token, const QString &password)
{
    QString err;
    const QString url = normalizeGatewayUrl(gatewayUrl, &err);
    if (url.isEmpty()) { m_keyError = err; emit changed(); return; }
    if (!validInvitePassword(password)) { m_keyError = tr("Choose a password with 8 to 200 characters."); emit changed(); return; }
    m_keyError.clear();
    if (m_storeWait) { m_keyError = tr("Waiting for the password store. Try again once it is available."); emit changed(); return; }
    if (paired()) {
        // An invite for the same gateway starts over. One for another gateway never drops the stored pairing on its own: the person
        // confirmed it in the UI ("Join <host>?") and leaves the old server first (forget()) before the redeem is asked for.
        if (QUrl(url).host().compare(QUrl(m_url).host(), Qt::CaseInsensitive) != 0) {
            m_keyError = tr("This device is already connected to %1. Leave that server first to join another one.").arg(QUrl(m_url).host());
            emit changed();
            return;
        }
        forget();
    }
    clearInvite();
    m_inviteActive = true;
    m_invitePassword = password;
    auto go = [this, url, token] {
        m_pendingUrl = url;
        const QString name = tr("Oriel on %1").arg(deviceLabel());
        const QString version = QCoreApplication::applicationVersion().isEmpty() ? QStringLiteral("dev") : QCoreApplication::applicationVersion();
        m_pairing->redeem(QUrl(url), token, name, QSysInfo::productType(), version);
    };
    if (m_identity->ready()) { go(); return; }
    m_keyBusy = true;
    emit changed();
    m_identity->keys()->generate([this, go](const QString &e) {
        m_keyBusy = false;
        if (!e.isEmpty() && !m_identity->ready()) { m_keyError = tr("Could not create the device key: %1").arg(e); m_invitePassword.clear(); m_inviteActive = false; emit changed(); return; }
        if (!e.isEmpty()) m_keyError = tr("The key could not be saved to the secure store, so this request only works until the app is closed.");
        go();
    });
}

void GatewayManager::setInvitePassword(const QString &password)
{
    if (!m_inviteActive || !paired()) return;
    if (!validInvitePassword(password)) { m_finishError = tr("Choose a password with 8 to 200 characters."); emit changed(); return; }
    m_invitePassword = password;
    m_finishError.clear();
    inviteFinish();
}

void GatewayManager::retryInviteFinish()
{
    if (m_inviteActive && paired() && !m_invitePassword.isEmpty()) { m_finishError.clear(); inviteFinish(); }
}

void GatewayManager::inviteFinish()
{
    if (!m_inviteActive || !paired() || m_finishBusy || m_invitePassword.isEmpty() || m_resultReady) return;
    const auto s = m_identity->signFinish(m_deviceId, m_api->serverNow());
    if (!s.ok) { m_finishError = tr("Could not sign with the device key."); emit changed(); return; }
    m_finishBusy = true;
    m_finishError.clear();
    m_api->setBaseUrl(QUrl(m_url));
    emit changed();
    const QString dev = m_deviceId;
    m_api->inviteFinish(dev, m_invitePassword, s, [this, dev](const GwReply &r) {
        if (dev != m_deviceId || !m_inviteActive) return;
        m_finishBusy = false;
        InviteProvisioned p;
        if (GatewayApi::parseProvisioned(r, &p, true)) { m_finishClockRetried = false; onProvisioned(p); return; }
        if (r.error == QLatin1String("bad_timestamp") && !m_finishClockRetried) { m_finishClockRetried = true; inviteFinish(); return; }   // the reply taught us the clock
        if (r.error == QLatin1String("already_finished")) {   // the account exists (a lost answer, or an app restart): only the ebook sync login is missing
            m_finishBusy = true;
            emit changed();
            fetchCredentials([this, dev](const GwReply &r2, const InviteProvisioned &c) {
                if (dev != m_deviceId || !m_inviteActive) return;
                m_finishBusy = false;
                if (!r2.ok && r2.error == QLatin1String("not_finished")) { m_finishError = tr("The server has not finished setting up your account yet. Trying again."); m_finishRetryable = true; emit changed(); return; }
                if (!r2.ok) { m_finishError = GatewayApi::describe(r2); m_finishRetryable = true; emit changed(); return; }
                InviteProvisioned q = c;
                q.absUser = m_inviteUser;
                onProvisioned(q);
            });
            return;
        }
        m_finishError = GatewayApi::describe(r);
        if (r.error == QLatin1String("bad_password")) m_invitePassword.clear();   // ask again
        m_finishRetryable = !(r.error == QLatin1String("user_disabled") || r.error == QLatin1String("not_approved") || r.error == QLatin1String("not_invite_device") || r.error == QLatin1String("bad_password"));
        emit changed();
    });
}

void GatewayManager::onProvisioned(const InviteProvisioned &p)
{
    m_result = p;
    m_resultReady = true;
    m_sessionAfterFinish = false;
    m_session->retryNow();   // the session from before the finish may be the limited one: ask for the full one
    if (!p.bbUrl.isEmpty()) emit bookbridgeReceived(p.bbUrl, p.bbUser, p.bbLanUrl, p.bbKey);
    emit changed();
    completeInvite();
}

// The sign-in goes through the gateway, so it waits for the gateway session (started when the device was approved).
void GatewayManager::completeInvite()
{
    if (!m_resultReady || !m_sessionAfterFinish || m_session->state() != GatewaySession::State::Active) return;
    const QString pw = m_invitePassword;
    InviteProvisioned p = m_result;
    QString url = p.absUrl;
    const QUrl a(url), b(m_url);
    if (!a.isValid() || a.host().toLower() != b.host().toLower() || (a.scheme() != QLatin1String("https") && a.scheme() != QLatin1String("http"))) url = m_url;
    clearInvite();   // the password and the result are dropped here; the settings marker goes with them
    m_settings->sync();
    emit changed();
    emit inviteFinished(url, p.absUser, pw);
}

void GatewayManager::fetchCredentials(const std::function<void(const GwReply &, const InviteProvisioned &)> &done)
{
    const auto s = m_identity->signCredentials(m_deviceId, m_api->serverNow());
    if (!s.ok) { GwReply r; r.error = QStringLiteral("sign"); done(r, {}); return; }
    m_api->setBaseUrl(QUrl(m_url));
    m_api->deviceCredentials(m_deviceId, s, [done](const GwReply &r) {
        InviteProvisioned p;
        if (GatewayApi::parseProvisioned(r, &p, false)) { done(r, p); return; }
        GwReply bad = r;
        if (bad.ok) { bad.ok = false; bad.error = QStringLiteral("frontdoor_unavailable"); }   // a 200 without a login in it
        done(bad, p);
    });
}

void GatewayManager::refetchCredentials()
{
    if (!paired() || m_credBusy) return;
    m_credBusy = true;
    m_credOk = false;
    m_credMsg.clear();
    emit changed();
    fetchCredentials([this](const GwReply &r, const InviteProvisioned &p) {
        m_credBusy = false;
        if (r.ok) {
            m_credOk = true;
            if (p.bbUrl.isEmpty()) m_credMsg = tr("The server sent a login but no address for ebook sync. Enter the address in the fields below.");
            else { m_credMsg = tr("Ebook sync login fetched from your server."); emit bookbridgeReceived(p.bbUrl, p.bbUser, p.bbLanUrl, p.bbKey); }
        } else if (r.error == QLatin1String("not_finished")) m_credMsg = tr("Your account is not set up yet. Finish the invite first, then fetch the ebook sync login.");
        else m_credMsg = r.error == QLatin1String("sign") ? tr("Could not sign with the device key.") : GatewayApi::describe(r);
        emit changed();
    });
}

QString GatewayManager::inviteStep() const
{
    using S = PairingClient::State;
    if (!paired()) {
        switch (m_pairing->state()) {
        case S::Starting: return QStringLiteral("redeeming");
        case S::Waiting: return QStringLiteral("waiting");
        case S::Approved: return QStringLiteral("finishing");
        case S::Idle: return m_keyBusy ? QStringLiteral("redeeming") : QStringLiteral("none");
        default: return QStringLiteral("failed");   // denied, expired, revoked, failed: the invite is spent, a new one is needed
        }
    }
    if (!m_inviteActive) return QStringLiteral("done");
    if (m_finishBusy) return QStringLiteral("finishing");
    if (m_resultReady) return QStringLiteral("signingIn");
    if (m_invitePassword.isEmpty()) return QStringLiteral("password");   // an app restart lost it
    if (!m_finishError.isEmpty()) return m_finishRetryable ? QStringLiteral("retry") : QStringLiteral("failed");
    return QStringLiteral("finishing");
}

QJsonObject GatewayManager::inviteJson() const
{
    using S = PairingClient::State;
    const QString step = inviteStep();
    QString msg = !m_keyError.isEmpty() ? m_keyError : m_finishError;
    if (msg.isEmpty() && !paired()) {
        switch (m_pairing->state()) {
        case S::Denied: msg = tr("The owner declined this invite."); break;
        case S::Expired: msg = tr("The owner did not answer in time. Ask for a new invite."); break;
        case S::Revoked: msg = tr("The gateway says this device has no access. Ask for a new invite."); break;
        case S::Failed: msg = m_pairing->error(); break;
        default: break;
        }
    }
    return QJsonObject{{"active", true}, {"step", step}, {"user", m_inviteUser.isEmpty() ? m_pairing->inviteUser() : m_inviteUser}, {"message", msg},
                       {"fingerprint", m_identity->fingerprint()}, {"secondsLeft", m_pairing->secondsLeft()}, {"canRetry", step == QLatin1String("retry")}};
}

} // namespace abp
