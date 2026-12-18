// SPDX-License-Identifier: MIT
// Async, signal-based Audiobookshelf HTTP client. No UI dependencies.
#pragma once
#include "abs_parse.h"
#include <QHash>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QUrl>
#include <functional>

namespace abp {

class AbsClient : public IPlaybackBackend {
    Q_OBJECT
public:
    explicit AbsClient(QObject *parent = nullptr, QNetworkAccessManager *nam = nullptr);

    // "https://host[:port][/prefix]". A missing scheme is treated as https.
    void setServerUrl(const QUrl &url);
    QUrl serverUrl() const { return m_base; }
    void setToken(const QString &token) { m_token = token; }
    bool hasToken() const { return !m_token.isEmpty(); }
    QString token() const { return m_token; }   // for the download source; never log it
    // Fire-and-forget safety valve for tests/slow links. Default 20 s.
    void setTimeoutMs(int ms) { m_timeoutMs = ms; }

    // URLs that embed the token as ?token= (what ABS expects for <img>/audio loaders that cannot send headers).
    QUrl coverUrl(const QString &bookId, int width = 0) const;
    QUrl resolveMediaUrl(const QUrl &relative) const;

    void login(const QString &username, const QString &password);
    void ping();
    void fetchLibraries();
    void fetchMe();                              // refreshes the progress cache
    void fetchItems(const QString &libraryId);   // fetches /api/me first so progress is merged
    void fetchItemDetail(const QString &bookId);

    // Bookmarks (GET /api/me, POST/PATCH/DELETE /api/me/item/{id}/bookmark). ABS keys a bookmark by (item, whole second).
    void fetchBookmarks(const QString &bookId);                                  // -> bookmarksReady
    void createBookmark(const QString &bookId, double timeSec, const QString &title);
    void renameBookmark(const QString &bookId, double timeSec, const QString &title);
    void deleteBookmark(const QString &bookId, double timeSec);
    QVector<Bookmark> bookmarksFor(const QString &bookId) const { return m_bookmarks.value(bookId); }

    // Removes the user's progress for a book (DELETE /api/me/progress/{id}); needs fetchMe/fetchItems first.
    void resetProgress(const QString &bookId);
    // Ebooks: the item's ebook file (GET /api/items/{id}/ebook) and the reading position (PATCH /api/me/progress/{id}).
    // `location` is an EPUB CFI, `fraction` 0..1 of the whole book. finished: -1 leave the flag alone, 0 clear, 1 set.
    void fetchEbook(const QString &bookId);                                      // -> ebookReady
    void saveEbookProgress(const QString &bookId, const QString &location, double fraction, int finished = -1);
    // Reads the saved position alone (offline-first reading: the file is already on disk). Always answers with
    // ebookPositionFetched(id, ok); on success progressFor(id) is current, including lastUpdate. `timeoutMs` > 0 shortens the wait.
    void fetchEbookPosition(const QString &bookId, int timeoutMs = 4000);
    // Uploads a position that was saved while the server was out of reach. `localTimeMs` is when the reader stopped there.
    // If the server's lastUpdate is newer (another device read on) the upload is skipped and ebookPositionSuperseded fires.
    void syncEbookProgress(const QString &bookId, const QString &location, double fraction, int finished, qint64 localTimeMs);
    BookProgress progressFor(const QString &bookId) const { return m_progress.value(bookId); }
    // Raw cover bytes (token sent as header). width 0 = server default size.
    void fetchCover(const QString &bookId, int width = 0);

    // IPlaybackBackend
    void startSession(const QString &bookId) override;
    void syncSession(const QString &sessionId, double currentSec, double listenedSec) override;
    void closeSession(const QString &sessionId, double currentSec, double listenedSec) override;

    // Strips the current token from text that might be shown or logged.
    QString scrub(QString text) const;

    static QJsonObject syncBody(double currentSec, double listenedSec, double durationSec);

signals:
    void loginSucceeded(const QString &token, const QString &username);
    void loginFailed(const QString &error);
    void pingFinished(bool ok, const QString &error);
    void librariesReady(const QVector<abp::LibraryInfo> &libs);
    void itemsReady(const QString &libraryId, const QVector<abp::BookSummary> &books);
    void itemDetailReady(const abp::BookDetail &detail);
    void progressReady(const QHash<QString, abp::BookProgress> &progress);
    void progressReset(const QString &bookId);
    void bookmarksReady(const QString &bookId, const QVector<abp::Bookmark> &bookmarks);   // sorted by time
    void ebookReady(const QString &bookId, const QByteArray &epub);
    void ebookProgressSaved(const QString &bookId);
    void ebookProgressDelivered(const QString &bookId, const QString &location);   // PATCH accepted (also after a sync)
    void ebookProgressFailed(const QString &bookId, const QString &location);      // PATCH or the check before it failed: keep it
    void ebookPositionFetched(const QString &bookId, bool ok);                      // ok false: server unreachable or auth failed
    void ebookPositionSuperseded(const QString &bookId);                           // the server holds a newer position
    void coverFetched(const QString &bookId, int width, const QByteArray &data, const QString &mime);
    void sessionSynced(const QString &sessionId);
    void sessionClosed(const QString &sessionId);
    // op: "libraries", "items", "item", "me", "sync", "close", "bookmarks", "progress", "cover", "ebook". authFailed = HTTP 401/403.
    void requestFailed(const QString &op, const QString &error, bool authFailed);

public:
    // Runs the event loop for at most timeoutMs until every request in flight has finished. Call once
    // on quit, after the final session close, so the last position is not dropped with the process.
    void flushPending(int timeoutMs = 2000);

private:
    int m_inflight = 0;
    struct Result {
        int status = 0;
        QJsonDocument doc;
        QString error;      // empty on success
        bool authFailed = false;
        QByteArray raw;     // body bytes (covers); doc is empty for non-JSON
        QString mime;
    };
    using Callback = std::function<void(const Result &)>;
    void send(const QByteArray &verb, const QString &path, const QJsonObject *body, Callback cb, bool auth = true, bool json = true, int timeoutMs = 0);
    QUrl endpoint(const QString &path) const;
    void failOp(const QString &op, const Result &r);

    QNetworkAccessManager *m_nam;
    QUrl m_base;
    QString m_token;
    int m_timeoutMs = 20000;
    QHash<QString, BookProgress> m_progress;
    QHash<QString, QVector<Bookmark>> m_bookmarks;
    void setBookmarks(const QVector<Bookmark> &all);
    void patchEbookProgress(const QString &bookId, const QString &location, double fraction, int finished);
    static void readProgress(BookProgress &bp, const QJsonObject &o);
    void bookmarkWrite(const QByteArray &verb, const QString &bookId, double key, const QString &title);
    QHash<QString, double> m_sessionDuration;   // sessionId -> book duration, sent with sync
    QHash<QString, double> m_unsentListened;    // sessionId -> listened seconds a failed sync did not deliver
};

} // namespace abp
Q_DECLARE_METATYPE(abp::LibraryInfo)
Q_DECLARE_METATYPE(abp::BookDetail)
Q_DECLARE_METATYPE(abp::BookProgress)
Q_DECLARE_METATYPE(abp::Bookmark)
Q_DECLARE_METATYPE(QVector<abp::Bookmark>)
