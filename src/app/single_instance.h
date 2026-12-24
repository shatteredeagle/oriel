// SPDX-License-Identifier: MIT
// One desktop window per data directory. The first process takes a QLockFile and listens on a local socket; a second
// process finds the lock held, asks the first to raise its window over that socket and exits. Not used by --core
// (the playback service has its own writer lock) or by tests.
#pragma once
#include <QLockFile>
#include <QObject>
#include <memory>

class QLocalServer;

namespace abp {

class SingleInstance : public QObject {
    Q_OBJECT
public:
    // `dir`: where the lock file lives; `name`: the socket name (a per-dir suffix is added).
    SingleInstance(const QString &dir, const QString &name, QObject *parent = nullptr);
    ~SingleInstance() override;
    // True: this process is the only one and now listens. False: another one holds the lock; it was asked to raise
    // its window (when `notify`), and the caller should exit.
    bool acquire(bool notify = true);
    QString serverName() const { return m_serverName; }

signals:
    void raiseRequested();     // another process was started and wants this window in front

private:
    QString m_dir, m_serverName;
    std::unique_ptr<QLockFile> m_lock;
    QLocalServer *m_server = nullptr;
};

} // namespace abp
