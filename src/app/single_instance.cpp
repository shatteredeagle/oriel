// SPDX-License-Identifier: MIT
#include "single_instance.h"
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QThread>
#include <QDir>
#include <QLocalServer>
#include <QLocalSocket>

namespace abp {

SingleInstance::SingleInstance(const QString &dir, const QString &name, QObject *parent) : QObject(parent), m_dir(dir)
{
    const QByteArray h = QCryptographicHash::hash(QDir(dir).absolutePath().toUtf8(), QCryptographicHash::Sha1).toHex().left(10);
    m_serverName = name + QLatin1Char('-') + QString::fromLatin1(h);
}

SingleInstance::~SingleInstance()
{
    if (m_server) m_server->close();
}

QString SingleInstance::launchToken()
{
    QString t = qEnvironmentVariable("XDG_ACTIVATION_TOKEN");
    if (t.isEmpty())
        t = qEnvironmentVariable("DESKTOP_STARTUP_ID");
    t = t.trimmed();
    if (t.size() > 256)
        return {};
    for (const QChar c : t)
        if (c.unicode() < 0x21 || c.unicode() > 0x7e)   // one printable ASCII word: it goes on a one-line protocol
            return {};
    return t;
}

bool SingleInstance::acquire(bool notify)
{
    return tryAcquire(notify) == Outcome::Owner;
}

SingleInstance::Outcome SingleInstance::tryAcquireWaiting(int waitMs, int stepMs, int answerMs)
{
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < waitMs) {
        if (tryAcquire(false, answerMs) == Outcome::Owner) return Outcome::Owner;
        QThread::msleep(unsigned(stepMs));
    }
    return tryAcquire(true, answerMs);
}

SingleInstance::Outcome SingleInstance::tryAcquire(bool notify, int answerMs)
{
    QDir().mkpath(m_dir);
    m_lock = std::make_unique<QLockFile>(QDir(m_dir).filePath(QStringLiteral("instance.lock")));
    m_lock->setStaleLockTime(0);   // a live owner never goes stale; the PID check clears a crashed one
    if (!m_lock->tryLock(0)) {
        m_lock.reset();
        bool answered = !notify;
        if (notify) {
            QLocalSocket s;
            s.connectToServer(m_serverName);
            if (s.waitForConnected(1500)) {
                const QString token = launchToken();
                s.write(token.isEmpty() ? QByteArray("raise\n") : "raise " + token.toLatin1() + "\n");
                s.waitForBytesWritten(1500);
                if (s.waitForReadyRead(answerMs))      // the first instance answers "ok" once it has been asked
                    answered = s.readAll().startsWith("ok");
                s.disconnectFromServer();
            }
        }
        return answered ? Outcome::Raised : Outcome::NoAnswer;
    }
    QLocalServer::removeServer(m_serverName);   // a crashed owner leaves the socket file behind
    m_server = new QLocalServer(this);
    m_server->setSocketOptions(QLocalServer::UserAccessOption);
    if (!m_server->listen(m_serverName)) qWarning("single instance: cannot listen on %s: %s", qPrintable(m_serverName), qPrintable(m_server->errorString()));
    connect(m_server, &QLocalServer::newConnection, this, [this] {
        while (QLocalSocket *c = m_server->nextPendingConnection()) {
            connect(c, &QLocalSocket::disconnected, c, &QObject::deleteLater);
            connect(c, &QLocalSocket::readyRead, this, [this, c] {
                const QByteArray line = c->readAll().trimmed();
                if (!line.startsWith("raise"))
                    return;
                QString token = QString::fromLatin1(line.mid(5).trimmed());
                if (token.size() > 256 || token.contains(QLatin1Char(' ')))
                    token.clear();
                c->write("ok\n");
                c->flush();
                emit raiseRequested(token);
            });
        }
    });
    return Outcome::Owner;
}

} // namespace abp
