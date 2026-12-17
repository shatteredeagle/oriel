// SPDX-License-Identifier: MIT
#include "offline_backend.h"
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace abp {

OfflineBackend::OfflineBackend(AbsClient *client, DownloadManager *downloads, QSettings *settings, QObject *parent)
    : IPlaybackBackend(parent), m_client(client), m_dl(downloads), m_settings(settings)
{
    connect(client, &IPlaybackBackend::sessionStarted, this, &OfflineBackend::onStarted);
    connect(client, &IPlaybackBackend::sessionFailed, this, &OfflineBackend::onFailed);
    connect(client, &AbsClient::sessionClosed, this, [this] { m_pendingCloses = qMax(0, m_pendingCloses - 1); });
    connect(client, &AbsClient::requestFailed, this, [this](const QString &op, const QString &, bool) {
        if (op == QLatin1String("close")) m_pendingCloses = qMax(0, m_pendingCloses - 1);
    });
}

void OfflineBackend::startSession(const QString &bookId) { m_client->startSession(bookId); }

void OfflineBackend::onStarted(const PlaybackSession &s)
{
    if (!m_dl || !m_dl->isDownloaded(s.bookId)) {
        emit sessionStarted(s);
        return;
    }
    saveChapters(s);   // lets the book start with its chapters when the server is not there
    emit sessionStarted(m_dl->resolveOffline(s));
}

void OfflineBackend::onFailed(const QString &bookId, const QString &error)
{
    if (m_dl) {
        PlaybackSession s = m_dl->offlineSession(bookId);
        if (!s.bookId.isEmpty()) {
            s.sessionId = QStringLiteral("offline:") + bookId;
            s.chapters = loadChapters(bookId);
            if (m_settings)
                s.startSec = m_settings->value(QStringLiteral("offline/position/") + bookId, 0.0).toDouble();
            emit sessionStarted(s);
            return;
        }
    }
    emit sessionFailed(bookId, error);
}

void OfflineBackend::syncSession(const QString &id, double cur, double listened)
{
    if (!isOfflineId(id)) return m_client->syncSession(id, cur, listened);
    if (m_settings) m_settings->setValue(QStringLiteral("offline/position/") + id.mid(8), cur);
}

void OfflineBackend::closeSession(const QString &id, double cur, double listened)
{
    if (!isOfflineId(id)) {
        ++m_pendingCloses;
        return m_client->closeSession(id, cur, listened);
    }
    syncSession(id, cur, listened);
}

QString OfflineBackend::chaptersFile(const QString &bookId) const
{
    return m_dl ? QDir(m_dl->bookDir(bookId)).filePath(QStringLiteral("chapters.json")) : QString();
}

void OfflineBackend::saveChapters(const PlaybackSession &s) const
{
    if (s.chapters.isEmpty()) return;
    QJsonArray a;
    for (const Chapter &c : s.chapters)
        a.append(QJsonObject{{"title", c.title}, {"start", c.startSec}, {"end", c.endSec}});
    QSaveFile f(chaptersFile(s.bookId));
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(a).toJson(QJsonDocument::Compact));
        f.commit();
    }
}

QVector<Chapter> OfflineBackend::loadChapters(const QString &bookId) const
{
    QVector<Chapter> out;
    QFile f(chaptersFile(bookId));
    if (!f.open(QIODevice::ReadOnly)) return out;
    for (const QJsonValue &v : QJsonDocument::fromJson(f.readAll()).array()) {
        const QJsonObject o = v.toObject();
        Chapter c;
        c.index = out.size();
        c.title = o.value("title").toString();
        c.startSec = o.value("start").toDouble();
        c.endSec = o.value("end").toDouble();
        out.append(c);
    }
    return out;
}

} // namespace abp
