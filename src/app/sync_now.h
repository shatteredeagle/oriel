// SPDX-License-Identifier: MIT
// "Sync now" (docs/sync.md): one user-triggered pass that refreshes the library from the server, pulls the user's progress
// (the same GET /api/me catch-up as network-regained / foreground) and pushes whatever progress is still queued here.
// State for the UI: idle -> syncing -> synced | error. Desktop Settings and Ctrl+R / Cmd+R (StandardKey.Refresh) call syncNow().
#pragma once
#include <QHash>
#include <QObject>
#include <QPair>
#include <QSet>
#include <QString>
#include <QTimer>
#include <QVariantList>

namespace abp {

class OrielCore;

class SyncNow : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString state READ state NOTIFY changed)               // "idle" | "syncing" | "synced" | "error"
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(qint64 lastSyncedMs READ lastSyncedMs NOTIFY changed)  // ms since epoch of the last good pass; 0 when none yet
    Q_PROPERTY(QString error READ error NOTIFY changed)
    // Things kept on this device that the server has not accepted: audio positions, "mark as finished" choices and ebook
    // positions. Sign-out asks it. The stores have no change signal, so it is re-counted on state changes and every 3 s.
    Q_PROPERTY(int pendingCount READ pendingCount NOTIFY changed)
    // Queues held for the OTHER accounts on this device (accounts/<tag>/): a list of {label, count}, only entries with count > 0.
    // The label is "user@server", or empty when the account was held by an older build (the UI then says "another account").
    Q_PROPERTY(QVariantList heldQueues READ heldQueues NOTIFY changed)
public:
    explicit SyncNow(OrielCore *core);
    QString state() const { return m_state; }
    bool busy() const { return m_state == QLatin1String("syncing"); }
    qint64 lastSyncedMs() const { return m_last; }
    QString error() const { return m_error; }
    int pendingCount() const { return m_pendingCount; }
    QVariantList heldQueues() const { return m_held; }
    Q_INVOKABLE void refreshPending();   // re-count now (emits changed when the number moved)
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
    int m_pendingCount = 0;
    QVariantList m_held;
    QTimer m_pendingTimer;
    QHash<QString, QPair<QString, int>> m_heldCache;   // account tag -> (file signature, queued count)
    bool m_libDone = false, m_pullDone = false, m_pullFailed = false;
    QSet<QString> m_upWaiting;
    QTimer m_guard;
};

} // namespace abp
