// SPDX-License-Identifier: MIT
#include "session.h"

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
}

void Session::set(bool loggedIn, bool busy, const QString &error)
{
    m_loggedIn = loggedIn;
    m_busy = busy;
    m_error = error;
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
    m_serverUrl = base;
    m_username = user.trimmed();
    m_client->setToken({});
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
        m_settings->setValue("server/url", m_serverUrl);
        m_settings->setValue("server/username", m_username);
        m_settings->sync();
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
    m_client->setToken({});
    m_settings->remove("server/username");   // keep the URL to prefill the login form
    m_settings->sync();
    m_store->remove(acct, [](const QString &) {});
    m_username.clear();
    set(false, false, {});
}

void Session::restore()
{
    const QString url = m_settings->value("server/url").toString();
    const QString user = m_settings->value("server/username").toString();
    m_serverUrl = url;
    m_username = user;
    if (url.isEmpty() || user.isEmpty()) {
        set(false, false, {});
        return;
    }
    const int gen = ++m_gen;
    set(false, true, {});
    m_store->read(account(url, user), [this, gen, url, user](const QString &token, const QString &err) {
        if (gen != m_gen)
            return;
        if (token.isEmpty()) {
            set(false, false, err);   // nothing stored: show the login form, with the URL/username prefilled
            return;
        }
        m_client->setServerUrl(QUrl(url));
        m_client->setToken(token);
        // Validate the token. Only a definite 401/403 signs us out; an unreachable server keeps the session.
        auto *ctx = new QObject(this);
        connect(m_client, &AbsClient::progressReady, ctx, [this, ctx, gen]() {
            ctx->deleteLater();
            if (gen == m_gen)
                set(true, false, {});
        });
        connect(m_client, &AbsClient::requestFailed, ctx, [this, ctx, gen, url, user](const QString &op, const QString &e, bool authFailed) {
            if (op != QLatin1String("me"))
                return;
            ctx->deleteLater();
            if (gen != m_gen)
                return;
            if (authFailed) {
                m_client->setToken({});
                m_store->remove(account(url, user), [](const QString &) {});
                set(false, false, tr("Your session expired. Sign in again."));
            } else {
                set(true, false, e);
            }
        });
        m_client->fetchMe();
    });
}

} // namespace abp
