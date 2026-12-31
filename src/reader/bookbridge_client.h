// SPDX-License-Identifier: MIT
// Client for BookBridge's KOSync-style "device sync" endpoints (the ebook side of an Audiobookshelf library).
// Base URL is the user's (a scheme-less address means https) own server (Settings -> Ebook sync server); authentication is the KOSync scheme:
// headers x-auth-user and x-auth-key (MD5 hex of the password). The key is never logged.
//   GET  <base>/device-sync/manifest                       books that have an EPUB: abs_id, title, size, content_hash, download_path
//   GET  <origin>/<download_path>                          the EPUB bytes
//   GET  <base>/device-sync/books/<abs_id>/word-map        200 ready, 202 still building, 409 no ebook; ETag supported
//   POST <base>/device-sync/books/<abs_id>/sync-now        202; asks BookBridge to propagate the reading position
// Files are cached under cacheDir (epubs by content hash, word maps by abs id with their ETag and map_version).
#pragma once
#include <QHash>
#include <QNetworkAccessManager>
#include <QObject>
#include <QUrl>

namespace abp {

struct BookBridgeBook {
    QString absId, title, filename, contentHash, downloadPath;
    qint64 size = 0;
};

class BookBridgeClient : public QObject {
    Q_OBJECT
public:
    explicit BookBridgeClient(QObject *parent = nullptr, QNetworkAccessManager *nam = nullptr);

    // baseUrl like "http://host:5758/koreader". Empty or invalid disables the client.
    void configure(const QUrl &baseUrl, const QString &user, const QString &password);
    void rebase(const QUrl &baseUrl);   // same login, another address (home network versus the gateway); the cached manifest is dropped
    // Same server and credentials as `o` (the key is already hashed; the password is never held here).
    void configureLike(const BookBridgeClient &o) { m_base = o.m_base; m_user = o.m_user; m_key = o.m_key; m_books.clear(); }
    bool isConfigured() const { return m_base.isValid() && !m_base.host().isEmpty() && !m_user.isEmpty() && !m_key.isEmpty(); }
    void setCacheDir(const QString &dir) { m_cacheDir = dir; }
    // Removes every EPUB and word map this client cached. Call it when the user signs out (the cache holds their books).
    void clearCache();
    // Limits (tests lower them): downloads above them are aborted; the cache keeps this many books / bytes, newest first.
    void setMaxEpubBytes(qint64 n) { m_maxEpubBytes = n; }
    static constexpr qint64 kMaxWordMapBytes = 64LL * 1024 * 1024;
    static constexpr qint64 kMaxManifestBytes = 16LL * 1024 * 1024;
    void setCacheLimits(int epubs, qint64 bytes, int wordMaps) { m_maxCachedEpubs = epubs; m_maxCacheBytes = bytes; m_maxCachedWordMaps = wordMaps; }
    QUrl baseUrl() const { return m_base; }
    QString cacheDir() const { return m_cacheDir; }
    // Retry delays for a 202 word map: first, then doubling up to maxMs. Tests shrink them.
    void setRetry(int firstMs, int maxMs, int attempts) { m_retryFirst = firstMs; m_retryMax = maxMs; m_retryAttempts = attempts; }

    void fetchManifest();                          // -> manifestReady / failed("manifest")
    bool hasBook(const QString &absId) const { return m_books.contains(absId); }
    int bookCount() const { return m_books.size(); }
    BookBridgeBook book(const QString &absId) const { return m_books.value(absId); }
    void fetchEpub(const QString &absId);          // -> epubReady (from cache when the content hash matches)
    void fetchWordMap(const QString &absId);       // -> wordMapReady / wordMapPending / noEbook / failed("wordmap")
    void syncNow(const QString &absId);            // fire and forget

    static QString md5Hex(const QString &password);

signals:
    void manifestReady();
    void epubReady(const QString &absId, const QByteArray &epub);
    void wordMapReady(const QString &absId, const QByteArray &json);
    void wordMapPending(const QString &absId, int attempt);
    void noEbook(const QString &absId);
    // op: "manifest", "epub", "wordmap". authFailed = 401/403.
    void failed(const QString &op, const QString &absId, const QString &error, bool authFailed);

private:
    QNetworkReply *get(const QUrl &url, const QByteArray &etag = {});
    QUrl endpoint(const QString &path) const;
    QString wordMapPath(const QString &absId) const;
    void evictCache(const QString &keepFile, const QString &absId);
    void fetchWordMapAttempt(const QString &absId, int attempt);
    QString errorText(QNetworkReply *r) const;

    QNetworkAccessManager *m_nam;
    QUrl m_base;
    QString m_user, m_key, m_cacheDir;
    QHash<QString, BookBridgeBook> m_books;
    qint64 m_maxEpubBytes = 256LL * 1024 * 1024;
    int m_maxCachedEpubs = 6, m_maxCachedWordMaps = 24;
    qint64 m_maxCacheBytes = 768LL * 1024 * 1024;
    int m_retryFirst = 3000, m_retryMax = 30000, m_retryAttempts = 8;
};

} // namespace abp
