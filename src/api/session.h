// SPDX-License-Identifier: MIT
#pragma once
#include "abs_client.h"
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
public:
    // Takes none of the pointers' ownership unless they are null (then defaults are created as children).
    explicit Session(QObject *parent = nullptr, AbsClient *client = nullptr, ITokenStore *store = nullptr,
                     QSettings *settings = nullptr);

    QString serverUrl() const { return m_serverUrl; }
    QString username() const { return m_username; }
    bool loggedIn() const { return m_loggedIn; }
    QString error() const { return m_error; }
    bool busy() const { return m_busy; }
    AbsClient *client() const { return m_client; }

    Q_INVOKABLE void login(const QString &url, const QString &user, const QString &password);
    Q_INVOKABLE void logout();
    Q_INVOKABLE void restore();

signals:
    void changed();
    void loggingOut();   // emitted just before the token is dropped

private:
    void set(bool loggedIn, bool busy, const QString &error);
    static QString account(const QString &url, const QString &user) { return user + QLatin1Char('@') + url; }

    AbsClient *m_client;
    ITokenStore *m_store;
    QSettings *m_settings;
    QString m_serverUrl, m_username, m_error;
    bool m_loggedIn = false, m_busy = false;
    int m_gen = 0;   // invalidates callbacks from an older login/restore
};

} // namespace abp
