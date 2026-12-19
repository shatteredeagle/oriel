// SPDX-License-Identifier: MIT
#include "cover_cache.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <algorithm>

namespace abp {

static bool safeId(const QString &id)
{
    if (id.isEmpty() || id.size() > 100)
        return false;
    for (const QChar c : id)
        if (!(c.isLetterOrNumber() || c == QLatin1Char('-') || c == QLatin1Char('_')))
            return false;
    return true;
}

CoverCache::CoverCache(AbsClient *client, const QString &dir, QObject *parent)
    : QObject(parent), m_client(client)
{
    m_dir = dir;
    if (m_dir.isEmpty()) {
        const QString portable = qEnvironmentVariable("ABP_DATA_DIR");
        m_dir = !portable.isEmpty() ? portable + QStringLiteral("/cache/covers")
                                    : QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/covers");
    }
    connect(client, &AbsClient::coverFetched, this, [this](const QString &id, int width, const QByteArray &data, const QString &) {
        const QString key = id + QLatin1Char(':') + QString::number(width);
        if (!m_pending.remove(key) || data.isEmpty())
            return;
        const QString path = pathFor(id, width);
        if (path.isEmpty())
            return;
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile f(path + QStringLiteral(".part"));
        if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size()) {
            f.remove();
            return;
        }
        f.close();
        QFile::remove(path);
        f.rename(path);
        trim();
        emit coverReady(id, width, QUrl::fromLocalFile(path));
    });
    connect(client, &AbsClient::requestFailed, this, [this](const QString &op, const QString &, bool) {
        if (op == QLatin1String("cover"))
            m_pending.clear();         // failures carry no id; let later requests retry
    });
}

QString CoverCache::pathFor(const QString &bookId, int width) const
{
    if (!safeId(bookId) || !m_client)
        return {};
    const QString server = QString::fromLatin1(
        QCryptographicHash::hash(m_client->serverUrl().toString().toUtf8(), QCryptographicHash::Sha1).toHex().left(10));
    return QStringLiteral("%1/%2/%3-%4.img").arg(m_dir, server, bookId).arg(width);
}

QUrl CoverCache::cachedUrl(const QString &bookId, int width)
{
    const QString p = pathFor(bookId, width);
    if (p.isEmpty() || !QFileInfo::exists(p))
        return {};
    QFile f(p);
    if (f.open(QIODevice::ReadWrite))      // bump mtime: the LRU clock
        f.setFileTime(QDateTime::currentDateTime(), QFileDevice::FileModificationTime);
    return QUrl::fromLocalFile(p);
}

bool CoverCache::adopt(const QString &bookId, int width, const QString &localFile)
{
    const QString p = pathFor(bookId, width);
    if (p.isEmpty() || localFile.isEmpty() || !QFileInfo::exists(localFile))
        return false;
    if (QFileInfo::exists(p))
        return true;
    QDir().mkpath(QFileInfo(p).absolutePath());
    if (!QFile::copy(localFile, p + QStringLiteral(".part")))
        return false;
    QFile::remove(p);
    if (!QFile::rename(p + QStringLiteral(".part"), p))
        return false;
    trim();
    return true;
}

void CoverCache::request(const QString &bookId, int width)
{
    if (!m_client || pathFor(bookId, width).isEmpty())
        return;
    if (const QUrl u = cachedUrl(bookId, width); u.isValid()) {
        emit coverReady(bookId, width, u);
        return;
    }
    const QString key = bookId + QLatin1Char(':') + QString::number(width);
    if (m_pending.contains(key))
        return;
    m_pending.insert(key);
    m_client->fetchCover(bookId, width);
}

QUrl CoverCache::url(const QString &bookId, int width)
{
    if (const QUrl u = cachedUrl(bookId, width); u.isValid())
        return u;
    request(bookId, width);
    return m_client ? m_client->coverUrl(bookId, width) : QUrl();
}

qint64 CoverCache::totalBytes() const
{
    qint64 n = 0;
    QDirIterator it(m_dir, {QStringLiteral("*.img")}, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext())
        n += QFileInfo(it.next()).size();
    return n;
}

void CoverCache::setMaxBytes(qint64 b)
{
    if (b == m_max)
        return;
    m_max = std::max<qint64>(0, b);
    emit maxBytesChanged();
    trim();
}

void CoverCache::trim()
{
    QList<QFileInfo> files;
    qint64 total = 0;
    QDirIterator it(m_dir, {QStringLiteral("*.img")}, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        files << QFileInfo(it.next());
        total += files.last().size();
    }
    std::sort(files.begin(), files.end(), [](const QFileInfo &a, const QFileInfo &b) { return a.lastModified() < b.lastModified(); });
    for (const QFileInfo &f : files) {
        if (total <= m_max)
            break;
        if (QFile::remove(f.absoluteFilePath()))
            total -= f.size();
    }
}

void CoverCache::clear()
{
    QDir(m_dir).removeRecursively();
    m_pending.clear();
}

} // namespace abp
