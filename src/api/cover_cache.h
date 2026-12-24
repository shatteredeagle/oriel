// SPDX-License-Identifier: MIT
// On-disk cover cache with a size cap (least recently used files are removed first). Core + Network only.
#pragma once
#include "abs_client.h"
#include <QPointer>
#include <QSet>
#include <QUrl>

namespace abp {

class CoverCache : public QObject {
    Q_OBJECT
    Q_PROPERTY(qint64 maxBytes READ maxBytes WRITE setMaxBytes NOTIFY maxBytesChanged)
public:
    // dir empty: $ABP_DATA_DIR/cache/covers if set, else <CacheLocation>/covers. Files live in a per-server subfolder.
    explicit CoverCache(AbsClient *client, const QString &dir = {}, QObject *parent = nullptr);

    qint64 maxBytes() const { return m_max; }
    void setMaxBytes(qint64 b);
    QString directory() const { return m_dir; }
    qint64 totalBytes() const;

    // file:// URL when cached (and marks it recently used), else an empty URL.
    Q_INVOKABLE QUrl cachedUrl(const QString &bookId, int width = 0);
    // What an Image should load: the cached file now, or (and starts a download) the server URL meanwhile.
    Q_INVOKABLE QUrl url(const QString &bookId, int width = 0);
    Q_INVOKABLE void request(const QString &bookId, int width = 0);   // download if missing -> coverReady
    Q_INVOKABLE void clear();
    // Copies a cover that already exists on disk (a downloaded book's own cover) into the cache slot for (bookId, width)
    // so file readers that only know the cache layout (Android's CoverProvider) find it offline. True when the slot is filled.
    bool adopt(const QString &bookId, int width, const QString &localFile);

signals:
    void coverReady(const QString &bookId, int width, const QUrl &fileUrl);
    void maxBytesChanged();

private:
    QString pathFor(const QString &bookId, int width) const;
    void trim();

    QString missingKey(const QString &bookId) const;
    void noteAdded(const QString &path, qint64 bytes);

    QPointer<AbsClient> m_client;
    QString m_dir, m_serverDir;
    qint64 m_max = 200LL * 1024 * 1024;
    QSet<QString> m_pending;
    QSet<QString> m_touched;     // files whose mtime was bumped (or written) in this run: touched at most once
    QSet<QString> m_missing;     // server + item id the server answered 404 for, in this run: not asked again
    qint64 m_total = 0;          // bytes on disk, kept in memory; valid once m_totalKnown (first scan)
    bool m_totalKnown = false;
};

} // namespace abp
