// SPDX-License-Identifier: MIT
#include "session.h"
#include <QJsonDocument>
#include <QJsonObject>
#include <QSysInfo>
#include <QTimer>
#include <QUuid>

#ifndef ORIEL_APP_VERSION
#define ORIEL_APP_VERSION "0.0.0"
#endif

namespace abp {

static QString normalizeUrl(QString u)
{
    u = u.trimmed();
    if (!u.isEmpty() && !u.contains(QStringLiteral("://")))
        u.prepend(QStringLiteral("https://"));
    // Drop what must never be stored or shown: user:password@, a query string and a fragment.
    QUrl parsed(u);
    if (parsed.isValid() && !parsed.host().isEmpty()) {
        parsed.setUserInfo(QString());
        parsed.setQuery(QString());
        parsed.setFragment(QString());
        u = parsed.toString(QUrl::FullyEncoded);
    }
    while (u.endsWith('/'))
        u.chop(1);
    return u;
}

Session::Session(QObject *parent, AbsClient *client, ITokenStore *store, QSettings *settings)
    : QObject(parent), m_client(client ? client : new AbsClient(this)),
      m_store(store ? store : new KeychainTokenStore(this)),
      m_settings(settings ? settings : new QSettings(QStringLiteral("oriel"), QStringLiteral("oriel"), this))
{
    // A random id per install (made once, kept with the settings), the real version and this machine's name: Audiobookshelf
    // tells devices apart by it, so two Oriel installs must not look like one.
    QString devId = m_settings->value(QStringLiteral("device/id")).toString();
    if (devId.size() < 16) {
        devId = QStringLiteral("oriel-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
        m_settings->setValue(QStringLiteral("device/id"), devId);
        m_settings->sync();
    }
    m_client->setDeviceInfo(devId, QSysInfo::machineHostName(), QStringLiteral(ORIEL_APP_VERSION));
    // The saved address and user name are known at once (not only when restore() reaches them, after the gateway and the store
    // answered): a sign-in form shown meanwhile, or after a failed restore, is filled in with them.
    m_serverUrl = m_settings->value(QStringLiteral("server/url")).toString();
    m_username = m_settings->value(QStringLiteral("server/username")).toString();
    // Short-lived access tokens: when the client refreshes, keep the new pair for the next start.
    connect(m_client, &AbsClient::tokenRefreshed, this, [this](const QString &access, const QString &refresh) {
        if (m_username.isEmpty() || m_serverUrl.isEmpty()) return;
        const QString acct = account(m_serverUrl, m_username);
        m_store->write(acct, access, [](const QString &) {});
        if (!refresh.isEmpty()) m_store->write(acct + QStringLiteral("#refresh"), refresh, [](const QString &) {});
    });
    connect(m_client, &AbsClient::requestFailed, this, [this](const QString &op, const QString &, bool authFailed) { onRequestFailed(op, authFailed); });
    m_gateway = new GatewayManager(m_store, m_settings, makeNam(this), this);
    connect(m_gateway, &GatewayManager::changed, this, &Session::gatewayChanged);
    // An invite finished: the account exists with the chosen password; sign in through the gateway.
    connect(m_gateway, &GatewayManager::inviteFinished, this, [this](const QString &url, const QString &user, const QString &pw) { login(url, user, pw); });
    connect(&RequestGate::instance(), &RequestGate::accessChanged, this, &Session::accessChanged);
    connect(&RequestGate::instance(), &RequestGate::blockedChanged, this, &Session::accessChanged);
    // The first Sign In at an Oriel gateway address (never paired): the Worker's own refusal names the gateway, so ask for access at once.
    connect(&RequestGate::instance(), &RequestGate::gatewayDetected, this, [this](const QString &origin) { m_gateway->requestAccessFromRefusal(origin); });
}

static QString hostOf(const QString &base);

QString Session::normalizedAddress(const QString &typed) { return normalizeUrl(typed); }

void Session::setProbe(const QString &state, const ProbeResult &r)
{
    QJsonObject o{{"state", state}, {"address", r.address}, {"host", r.host}, {"origin", r.origin}, {"message", r.message}};
    const QString j = QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
    if (j == m_probeJson) return;
    m_probeJson = j;
    emit probeChanged();
}

void Session::probeReset()
{
    if (m_probe) m_probe->cancel();
    setProbe(QStringLiteral("idle"));
}

// Step 1 of the phone sign-in: find out what is at the address before asking for credentials (src/api/server_probe.h).
void Session::probeServer(const QString &typed)
{
    const QString base = normalizeUrl(typed);
    if (!m_probe) {
        m_probe = new ServerProbe(makeNam(this), this);
        // A saved Cloudflare Access token goes with the probe the way it goes with a sign-in: only to the host it is bound to.
        m_probe->setDecorator([](QNetworkRequest &req) { RequestGate::instance().apply(req); });
        connect(m_probe, &ServerProbe::finished, this, [this](const ProbeResult &r) {
            setProbe(ProbeResult::kindName(r.kind), r);
            if (r.kind != ProbeResult::Kind::Gateway) return;
            // Already paired with this gateway: nothing to ask. Otherwise start the pairing request now; step 2 shows its code.
            const bool same = m_gateway->paired() && QUrl(m_gateway->gatewayUrl()).host().toLower() == QUrl(r.origin).host().toLower();
            if (!same) m_gateway->requestAccess(r.origin);
        });
    }
    if (base.isEmpty()) {
        ProbeResult r;
        r.message = tr("Enter the address of your server.");
        setProbe(QStringLiteral("unreachable"), r);
        return;
    }
    // The token a user saved belongs to one host (login rules): use it for the probe under the same condition.
    if (RequestGate::instance().hasAccess()) {
        const QString host = hostOf(base);
        const QString bound = RequestGate::instance().accessHost();
        if (m_accessFresh || bound.isEmpty()) { bindAccessTo(host); RequestGate::instance().setServerOrigin(QUrl(base)); }
    }
    ProbeResult r;
    r.address = base;
    setProbe(QStringLiteral("checking"), r);
    m_probe->start(base);
}

// One handler for an auth failure while the app runs (the restore path has its own, keyed to the 'me' probe). By the time
// requestFailed(authFailed) arrives the client has already tried POST /auth/refresh, so this means the refresh was refused or
// there was none. Only Audiobookshelf's own 401 ends the session; the queue, downloads and settings stay where they are.
void Session::onRequestFailed(const QString &op, bool authFailed)
{
    if (!authFailed || !m_loggedIn) return;
    if (!m_client->isAbsAuthFailure()) {
        qInfo("auth: %s refused, but not by Audiobookshelf's own 401 (proxy, gateway or a 403): staying signed in", qPrintable(op));
        return;
    }
    qInfo("auth: %s got a 401 after the refresh was refused: session expired, signing out in memory", qPrintable(op));
    emit sessionExpired();
    ++m_gen;
    const QString acct = account(m_serverUrl, m_username);
    m_client->setToken({});
    m_client->setRefreshToken({});
    m_store->remove(acct, [](const QString &) {});   // the dead credentials only; server/username stay for the prefilled form
    m_store->remove(acct + QStringLiteral("#refresh"), [](const QString &) {});
    set(false, false, tr("Your session expired. Sign in again."));
}

static void noteServerHost(const QString &base)
{
    RequestGate::instance().setServerOrigin(QUrl(base));
}

static QString hostOf(const QString &base) { return QUrl(base).host().toLower(); }

// The service token belongs to one host (R3S-5). It is kept in the gate with that host and in the settings (the host is not secret).
void Session::bindAccessTo(const QString &host)
{
    const CfAccess a = RequestGate::instance().access();
    if (!a.valid()) return;
    RequestGate::instance().setAccess(a, host);
    if (host.isEmpty()) m_settings->remove(QStringLiteral("access/host"));
    else m_settings->setValue(QStringLiteral("access/host"), host);
    m_settings->sync();
}

void Session::setRemoteAccess(const QString &idOrToken, const QString &secret)
{
    QString err;
    const CfAccess a = CfAccess::parse(idOrToken, secret, &err);
    if (!a.valid()) {
        m_accessError = err;
        emit accessChanged();
        return;
    }
    m_accessError.clear();
    // Bound to the address in use now; entered before any address is known, it binds to the first one signed in to. Until that
    // sign-in succeeds a different address typed on the form takes it over (the user just entered it for that server).
    m_accessFresh = true;
    RequestGate::instance().setAccess(a, hostOf(m_serverUrl));   // in use at once (this emits accessChanged)
    bindAccessTo(hostOf(m_serverUrl));
    m_store->write(accessAccount(), a.joined(), [this](const QString &e) {
        if (e.isEmpty()) return;
        m_accessError = tr("Saved for this run, but the password store is unavailable, so you will need to enter it again next time.");
        emit accessChanged();
    });
}

void Session::clearRemoteAccess()
{
    m_accessError.clear();
    RequestGate::instance().setAccess({});
    m_settings->remove(QStringLiteral("access/host"));
    m_accessFresh = false;
    m_store->remove(accessAccount(), [](const QString &) {});
}

// Reads the service token before anything else: the very first request (validating the stored token) already needs it.
void Session::loadAccess(std::function<void()> then)
{
    if (RequestGate::instance().hasAccess()) { then(); return; }   // set this run (login screen) or by a test
    m_store->read(accessAccount(), [this, then](const QString &v, const QString &) {
        if (!v.isEmpty() && !RequestGate::instance().hasAccess()) {
            const CfAccess a = CfAccess::parse(v);
            // A token saved before it was bound to a host (older versions) is taken as the saved server's; one bound to another
            // server than the saved sign-in is left in the store and not used.
            const QString bound = m_settings->value(QStringLiteral("access/host")).toString().toLower();
            const QString saved = hostOf(m_settings->value(QStringLiteral("server/url")).toString());
            if (a.valid() && (bound.isEmpty() || saved.isEmpty() || bound == saved)) {
                RequestGate::instance().setAccess(a, bound.isEmpty() ? saved : bound);
                if (bound.isEmpty() && !saved.isEmpty()) bindAccessTo(saved);
            }
        }
        then();
    });
}

void Session::set(bool loggedIn, bool busy, const QString &error)
{
    m_loggedIn = loggedIn;
    m_busy = busy;
    m_error = error;
    if (!busy) m_ready = true;
    emit changed();
}

void Session::login(const QString &url, const QString &user, const QString &password)
{
    const QString base = normalizeUrl(url);
    if (base.isEmpty() || user.trimmed().isEmpty()) {
        set(false, false, tr("Enter the server address and your username."));
        return;
    }
    const int gen = ++m_gen;
    const bool otherAccount = account(base, user.trimmed()) != account(m_serverUrl, m_username);
    m_serverUrl = base;
    noteServerHost(base);
    m_username = user.trimmed();
    m_client->setToken({});
    m_client->setRefreshToken({});   // nothing of the previous account is used or refreshed for this one
    if (otherAccount) m_client->clearCookies();
    if (RequestGate::instance().hasAccess()) {
        const QString host = hostOf(base);
        const QString bound = RequestGate::instance().accessHost();
        if (m_accessFresh || bound.isEmpty()) {
            bindAccessTo(host);
        } else if (bound != host) {
            m_accessError = tr("The saved remote-access token belongs to %1 and is not sent to %2. Add the token for this server to use it here.").arg(bound, host);
            emit accessChanged();
        }
    }
    m_client->setServerUrl(QUrl(base));
    set(false, true, {});

    // One-shot connections for this attempt.
    auto *ctx = new QObject(this);
    connect(m_client, &AbsClient::loginFailed, ctx, [this, ctx, gen](const QString &err) {
        ctx->deleteLater();
        if (gen == m_gen)
            set(false, false, err);
    });
    connect(m_client, &AbsClient::loginSucceeded, ctx, [this, ctx, gen](const QString &token, const QString &name) {
        ctx->deleteLater();
        if (gen != m_gen)
            return;
        m_username = name;
        m_accessFresh = false;
        m_settings->setValue("server/url", m_serverUrl);
        m_settings->setValue("server/username", m_username);
        m_settings->sync();
        qInfo("session: signed in, refresh token %s", m_client->refreshToken().isEmpty() ? "not issued (the session ends when the access token expires)" : "stored");
        if (!m_client->refreshToken().isEmpty())   // the server issued a refresh token (ABS 2.26+)
            m_store->write(account(m_serverUrl, m_username) + QStringLiteral("#refresh"), m_client->refreshToken(), [](const QString &) {});
        m_store->write(account(m_serverUrl, m_username), token, [this, gen](const QString &err) {
            if (gen != m_gen)
                return;
            // Logged in for this run even when the keychain is unavailable; say so.
            set(true, false, err.isEmpty() ? QString() : tr("Signed in, but the password store is unavailable, so you will need to sign in again next time."));
        });
    });
    m_client->login(user.trimmed(), password);
}

void Session::logout()
{
    emit loggingOut();   // listeners (the player) close their server session while the token is still valid
    ++m_gen;
    const QString acct = account(m_serverUrl, m_username);
    if (m_loggedIn) m_client->serverLogout();   // the refresh token must not stay valid on the server (best effort, sent before it is dropped)
    m_client->setToken({});
    m_settings->remove("server/username");   // keep the URL to prefill the login form
    m_settings->sync();
    m_client->setRefreshToken({});
    m_client->clearCookies();   // the refresh_token cookie of this account must not ride along with the next one's requests
    m_store->remove(acct, [](const QString &) {});
    m_store->remove(acct + QStringLiteral("#refresh"), [](const QString &) {});
    m_username.clear();
    set(false, false, {});
}

void Session::restore()
{
    const int gen = ++m_gen;
    m_storeRetries = 0;
    qInfo("session: restore: starting (saved address %s, user %s)", m_serverUrl.isEmpty() ? "none" : "present", m_username.isEmpty() ? "none" : "present");
    // Gateway mode first (its session must exist before the first request), then the Access token, then the stored sign-in.
    m_gateway->restore([this, gen] { loadAccess([this, gen] { if (gen == m_gen) restoreWithAccess(); }); });
}

void Session::cancelRestore()
{
    if (m_loggedIn || m_ready) return;       // nothing is being restored
    ++m_gen;                                 // the keychain, gateway and /api/me callbacks of the restore are now stale
    qInfo("session: restore: cancelled by the user, showing the sign-in form");
    m_serverUrl = m_settings->value("server/url").toString();
    m_username = m_settings->value("server/username").toString();
    set(false, false, {});
}

void Session::restoreWithAccess()
{
    const QString url = m_settings->value("server/url").toString();
    const QString user = m_settings->value("server/username").toString();
    m_serverUrl = url;
    m_username = user;
    if (url.isEmpty() || user.isEmpty()) {
        qInfo("session: restore: no saved %s, showing the sign-in form", url.isEmpty() ? "server address" : "user name");
        set(false, false, {});
        return;
    }
    const int gen = ++m_gen;
    noteServerHost(url);
    set(false, true, {});
    m_store->read(account(url, user), [this, gen, url, user](const QString &token, const QString &err) {
        if (gen != m_gen)
            return;
        if (token.isEmpty() && !err.isEmpty()) {
            // The store could not be read (locked wallet, Keystore busy): that is "cannot check yet", not "signed out". Retry a few
            // times by itself (2 s, 4 s, 8 s, 16 s), then offer Try again (restore()) with a plain sentence, never the raw store error.
            if (m_storeRetries < 4) {
                const int ms = m_storeRetryMs << m_storeRetries++;
                QTimer::singleShot(ms, this, [this, gen] { if (gen == m_gen) restoreWithAccess(); });
                return;   // stays busy
            }
            m_storeRetries = 0;
            set(false, false, tr("The password store is not available right now. Your sign-in is kept. Oriel tries again when you open the app."));
            return;
        }
        m_storeRetries = 0;
        if (token.isEmpty()) {
            qInfo("session: restore: no stored access token, showing the sign-in form with the saved address and user");
            set(false, false, {});   // nothing stored: show the login form, with the URL/username prefilled
            return;
        }
        m_client->setServerUrl(QUrl(url));
        m_client->setToken(token);
        // Validate the token. Only a definite 401/403 signs us out; an unreachable server keeps the session.
        auto *ctx = new QObject(this);
        connect(m_client, &AbsClient::progressReady, ctx, [this, ctx, gen]() {
            ctx->deleteLater();
            if (gen != m_gen) return;
            qInfo("session: restore: the stored session is valid, signed in");
            set(true, false, {});
        });
        connect(m_client, &AbsClient::requestFailed, ctx, [this, ctx, gen, url, user](const QString &op, const QString &e, bool authFailed) {
            if (op != QLatin1String("me"))
                return;
            ctx->deleteLater();
            if (gen != m_gen)
                return;
            // Only Audiobookshelf's own 401 (after the refresh, if there was one, was refused) ends the stored sign-in. Any other
            // refusal (a 403, a Cloudflare block or challenge page on the gateway hostname, a proxy, a captive portal) says nothing
            // about the credentials: "cannot check now", they stay for the next start (R3S-7).
            if (authFailed && !m_client->isAbsAuthFailure()) {
                qInfo("session: restore: refused, but not by an Audiobookshelf 401: signed out for this run, the stored token is kept");
                m_client->setToken({});
                m_client->setRefreshToken({});
                set(false, false, tr("The server address answered 'not authorised', but not Audiobookshelf itself (a proxy or sign-in page?). Check the connection and try again."));
            } else if (authFailed) {
                qInfo("session: restore: Audiobookshelf refused the stored session (no refresh token, or it was refused): signed out");
                m_client->setToken({});
                m_client->setRefreshToken({});
                m_store->remove(account(url, user), [](const QString &) {});
                m_store->remove(account(url, user) + QStringLiteral("#refresh"), [](const QString &) {});
                set(false, false, tr("Your session expired. Sign in again."));
            } else {
                qInfo("session: restore: server unreachable or busy, keeping the session offline");
                set(true, false, e);
            }
        });
        // The refresh token (if the server issued one) must be in place before the first request can meet a 401.
        m_store->read(account(url, user) + QStringLiteral("#refresh"), [this, gen](const QString &rt, const QString &) {
            if (gen != m_gen) return;
            if (!rt.isEmpty()) m_client->setRefreshToken(rt);
            qInfo("session: restore: access token found, refresh token %s; validating", rt.isEmpty() ? "missing" : "found");
            m_client->fetchMe();
        });
    });
}

} // namespace abp
