// SPDX-License-Identifier: MIT
// Where an invite enters the app (UI process): a link the system opened the app with (Android App Link, iOS universal link, the
// oriel://invite fallback, a command-line argument) or text pasted into the onboarding page. Published to QML as `invites`.
// It holds one parsed invite (gateway address + token) until the onboarding page takes it; nothing here is stored on disk.
#pragma once
#include <QObject>
#include <QUrl>

namespace abp {

class InviteIntake : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool pending READ pending NOTIFY changed)
    Q_PROPERTY(QString gateway READ gateway NOTIFY changed)
    Q_PROPERTY(QString token READ token NOTIFY changed)
    Q_PROPERTY(bool isCode READ isCode NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
public:
    explicit InviteIntake(QObject *parent = nullptr) : QObject(parent) {}
    bool pending() const { return m_pending; }
    QString gateway() const { return m_gateway; }
    QString token() const { return m_token; }
    bool isCode() const { return m_isCode; }
    QString error() const { return m_error; }

    // Paste field / typed code. `address` is what is in the address field (a code needs it). Sets pending or error.
    Q_INVOKABLE bool submit(const QString &text, const QString &address = QString());
    Q_INVOKABLE void clear();
    // A URL from the system. Returns true when it was an invite link (consumed).
    bool handleUrl(const QUrl &url);
    // Registers the url handlers: oriel:// everywhere, https:// on the phones (links that are not invites are passed on to the system).
    void install();

public slots:
    void onOrielUrl(const QUrl &url) { handleUrl(url); }
    void onHttpsUrl(const QUrl &url);   // an invite link is ours; any other https URL goes on to the system

signals:
    void changed();
    void received();   // a link arrived (not a paste): the page should show it now

private:
    bool m_pending = false, m_isCode = false;
    QString m_gateway, m_token, m_error;
};

} // namespace abp
