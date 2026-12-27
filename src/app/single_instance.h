// SPDX-License-Identifier: MIT
// One desktop window per data directory. The first process takes a QLockFile and listens on a local socket; a second
// process finds the lock held, asks the first to raise its window over that socket (passing the XDG activation token its launcher gave it, which Wayland needs before the first window may come forward), waits for the answer and exits. With no answer the caller says so and may offer to start anyway. Not used by --core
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
    enum class Outcome {
        Owner,       // the only process: now listening
        Raised,      // another process holds the lock and answered the raise request
        NoAnswer,    // another process holds the lock but did not answer within answerMs (hung, or an unrelated holder)
    };
    Outcome tryAcquire(bool notify = true, int answerMs = 2000);
    // For a process the updater started while the old one is still shutting down: tries quietly (no raise request) every
    // `stepMs` for up to `waitMs`, then makes one normal attempt. Owner as soon as the lock is free.
    Outcome tryAcquireWaiting(int waitMs, int stepMs = 200, int answerMs = 2000);
    // The launcher's activation token (XDG_ACTIVATION_TOKEN, else DESKTOP_STARTUP_ID), cleaned; empty when there is none.
    static QString launchToken();
    QString serverName() const { return m_serverName; }

signals:
    void raiseRequested(const QString &activationToken);     // another process was started and wants this window in front

private:
    QString m_dir, m_serverName;
    std::unique_ptr<QLockFile> m_lock;
    QLocalServer *m_server = nullptr;
};

} // namespace abp
