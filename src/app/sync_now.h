// SPDX-License-Identifier: MIT
// "Sync now" (docs/sync.md): one user-triggered pass that refreshes the library from the server, pulls the user's progress
// (the same GET /api/me catch-up as network-regained / foreground) and pushes whatever progress is still queued here.
// State for the UI: idle -> syncing -> synced | error. Desktop Settings and Ctrl+R / Cmd+R (StandardKey.Refresh) call syncNow().
#pragma once
#include <QObject>
#include <QSet>
#include <QString>
#include <QTimer>

namespace abp {

class OrielCore;

class SyncNow : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString state READ state NOTIFY changed)               // "idle" | "syncing" | "synced" | "error"
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(qint64 lastSyncedMs READ lastSyncedMs NOTIFY changed)  // ms since epoch of the last good pass; 0 when none yet
    Q_PROPERTY(QString error READ error NOTIFY changed)
public:
    explicit SyncNow(OrielCore *core);
    QString state() const { return m_state; }
    bool busy() const { return m_state == QLatin1String("syncing"); }
    qint64 lastSyncedMs() const { return m_last; }
    QString error() const { return m_error; }
    // Starts a pass; ignored while one runs.
    Q_INVOKABLE void syncNow();
signals:
    void changed();
private:
    void finishIfDone();
    void fail(const QString &why);
    void setState(const QString &s, const QString &err = {});

    OrielCore *m_core;
    QString m_state = QStringLiteral("idle");
    QString m_error;
    qint64 m_last = 0;
    bool m_libDone = false, m_pullDone = false, m_pullFailed = false;
    QSet<QString> m_upWaiting;
    QTimer m_guard;
};

} // namespace abp
