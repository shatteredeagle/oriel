// SPDX-License-Identifier: MIT
#include "single_instance.h"
#include <QCryptographicHash>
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

bool SingleInstance::acquire(bool notify)
{
    QDir().mkpath(m_dir);
    m_lock = std::make_unique<QLockFile>(QDir(m_dir).filePath(QStringLiteral("instance.lock")));
    m_lock->setStaleLockTime(0);   // a live owner never goes stale; the PID check clears a crashed one
    if (!m_lock->tryLock(0)) {
        m_lock.reset();
        if (notify) {
            QLocalSocket s;
            s.connectToServer(m_serverName);
            if (s.waitForConnected(1500)) {
                s.write("raise\n");
                s.waitForBytesWritten(1500);
                s.disconnectFromServer();
            }
        }
        return false;
    }
    QLocalServer::removeServer(m_serverName);   // a crashed owner leaves the socket file behind
    m_server = new QLocalServer(this);
    m_server->setSocketOptions(QLocalServer::UserAccessOption);
    if (!m_server->listen(m_serverName)) qWarning("single instance: cannot listen on %s: %s", qPrintable(m_serverName), qPrintable(m_server->errorString()));
    connect(m_server, &QLocalServer::newConnection, this, [this] {
        while (QLocalSocket *c = m_server->nextPendingConnection()) {
            connect(c, &QLocalSocket::disconnected, c, &QObject::deleteLater);
            connect(c, &QLocalSocket::readyRead, this, [this, c] { c->readAll(); emit raiseRequested(); });
        }
    });
    return true;
}

} // namespace abp
