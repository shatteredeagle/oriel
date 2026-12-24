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
        noteAdded(path, data.size());
        emit coverReady(id, width, QUrl::fromLocalFile(path));
    });
    // A failure releases only its own request. A 404 is remembered for the run (an item without a cover is not asked for again
    // every time a delegate is built); any other failure (offline, timeout) is retried by the next request.
    connect(client, &AbsClient::coverFailed, this, [this](const QString &id, int width, bool notFound) {
        m_pending.remove(id + QLatin1Char(':') + QString::number(width));
        if (notFound)
            m_missing.insert(missingKey(id));
    });
}

QString CoverCache::missingKey(const QString &bookId) const
{
    return (m_client ? m_client->serverUrl().toString() : QString()) + QLatin1Char('|') + bookId;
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
    if (!m_touched.contains(p)) {          // bump mtime (the LRU clock) once per file per run, not on every delegate
        m_touched.insert(p);
        QFile f(p);
        if (f.open(QIODevice::ReadWrite))
            f.setFileTime(QDateTime::currentDateTime(), QFileDevice::FileModificationTime);
    }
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
    noteAdded(p, QFileInfo(p).size());
    return true;
}

void CoverCache::request(const QString &bookId, int width)
{
    if (!m_client || pathFor(bookId, width).isEmpty() || m_missing.contains(missingKey(bookId)))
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
    if (m_missing.contains(missingKey(bookId)))
        return {};                         // the server has no cover: the placeholder, and no further request from the view either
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

void CoverCache::noteAdded(const QString &path, qint64 bytes)
{
    m_touched.insert(path);                // freshly written: its mtime is current already
    if (!m_totalKnown) {                   // first write of the run: one scan (it includes this file)
        trim();
        return;
    }
    m_total += bytes;
    if (m_total > m_max)
        trim();
}

// Walks the directory (the only walk: it runs at the first write and again only when the in-memory size passes the limit),
// removes the least recently used files down to 90% of the limit so the next few covers do not trigger another walk.
void CoverCache::trim()
{
    QList<QFileInfo> files;
    qint64 total = 0;
    QDirIterator it(m_dir, {QStringLiteral("*.img")}, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        files << QFileInfo(it.next());
        total += files.last().size();
    }
    m_total = total;
    m_totalKnown = true;
    if (total <= m_max)
        return;
    const qint64 target = m_max - m_max / 10;
    std::sort(files.begin(), files.end(), [](const QFileInfo &a, const QFileInfo &b) { return a.lastModified() < b.lastModified(); });
    for (const QFileInfo &f : files) {
        if (m_total <= target)
            break;
        if (QFile::remove(f.absoluteFilePath())) {
            m_total -= f.size();
            m_touched.remove(f.absoluteFilePath());
        }
    }
}

void CoverCache::clear()
{
    QDir(m_dir).removeRecursively();
    m_pending.clear();
    m_touched.clear();
    m_missing.clear();
    m_total = 0;
    m_totalKnown = true;
}

} // namespace abp
