// SPDX-License-Identifier: MIT
// Async, signal-based Audiobookshelf HTTP client. No UI dependencies.
#pragma once
#include "abs_parse.h"
#include "ebook_pending.h"
#include <QHash>
#include <QList>
#include <QPair>
#include <QSet>
#include <QJsonDocument>
#include <QElapsedTimer>
#include <QNetworkAccessManager>
#include <QUrl>
#include <functional>

namespace abp {

// An audio position (and optionally the listening time of an offline session) to deliver to the server.
struct AudioUpload {
    QString bookId;
    double positionSec = 0, durationSec = 0;
    double listenedSec = 0;       // cumulative for sessionId; > 0 sends POST /api/session/local first
    QString sessionId;            // stable id of the offline session (the server replaces, so a retry is safe)
    qint64 startedAtMs = 0;
    double startSec = 0;
    QString title, author;
    bool patchPosition = true;    // false: the server's position stays, only the listening time is delivered
};

class AbsClient : public IPlaybackBackend {
    Q_OBJECT
public:
    explicit AbsClient(QObject *parent = nullptr, QNetworkAccessManager *nam = nullptr);

    // "https://host[:port][/prefix]". A missing scheme is treated as https.
    void setServerUrl(const QUrl &url);
    QUrl serverUrl() const { return m_base; }
    // Dropping the access or refresh token (sign-out, a new sign-in) also invalidates a refresh that is still in flight: its answer is
    // discarded instead of putting the old account's tokens back (R3S-12).
    void setToken(const QString &token) { if (token.isEmpty()) ++m_authGen; m_token = token; }
    // Tells the server to end this session (POST /logout with the refresh token, ABS 2.26+), best effort and without waiting. Call it
    // while the tokens are still held; a client with no refresh token sends nothing.
    void serverLogout();
    // Forgets every cookie the network manager holds (the refresh_token cookie of the previous account).
    void clearCookies();
    // Identity sent in deviceInfo of play/sync requests: a random per-install id (Session persists it), the app version, a device name.
    void setDeviceInfo(const QString &id, const QString &name, const QString &version)
    {
        if (!id.isEmpty()) m_deviceId = id;
        if (!name.isEmpty()) m_deviceName = name;
        if (!version.isEmpty()) m_clientVersion = version;
    }
    QString deviceId() const { return m_deviceId; }
    // True when the last failure signalled by requestFailed(authFailed = true) came from Audiobookshelf itself (Express server),
    // not from a proxy, WAF or captive portal in front of it. Session uses it to decide whether a stored token may be deleted.
    bool lastAuthFailureFromAbs() const { return m_lastAuthFromAbs; }
    // Whether a 401/403 that RequestGate did not take for a gateway refusal was written by Audiobookshelf. Any of:
    //  - X-Powered-By: Express (ABS's own server, when nothing in between removed it);
    //  - the request went through the Oriel gateway Worker (`throughGateway`): the Worker strips X-Powered-By, and every error it
    //    makes itself carries X-Oriel-Gateway-Error (RequestGate catches those first). A refusal without that header may still be
    //    Cloudflare's own (a WAF rule, a country block, a challenge page: R3S-7), so only a 401 with Audiobookshelf's bare
    //    "Unauthorized" body counts, which the Worker passes through;
    //  - the body is passport's bare "Unauthorized" with no WWW-Authenticate challenge (what ABS's JWT check answers; a Basic-auth
    //    proxy sends a challenge, an HTML sign-in page is not that text).
    static bool isAbsAuthFailure(int status, const QList<QPair<QByteArray, QByteArray>> &headers, const QByteArray &body, bool throughGateway);
    // The value of a `refresh_token` cookie in these Set-Cookie headers ("" if none). Behind the gateway the Worker drops the
    // x-return-tokens / x-refresh-token request headers, so Audiobookshelf hands the refresh token out only as this cookie.
    static QString refreshCookieIn(const QList<QPair<QByteArray, QByteArray>> &headers);
    // The failure behind requestFailed(authFailed) is Audiobookshelf's own HTTP 401 and the refresh (if any) was refused or absent:
    // the session is really over. A 403 (no permission for one resource), a proxy/WAF answer or a gateway refusal is not.
    bool isAbsAuthFailure() const { return m_lastAuthFromAbs && m_lastAuthStatus == 401; }
    bool hasToken() const { return !m_token.isEmpty(); }
    QString token() const { return m_token; }   // for the download source; never log it
    // Short-lived access tokens (Audiobookshelf 2.26+): with a refresh token a 401 is answered by POST /auth/refresh and
    // one retry. Empty (a legacy long-lived token, an API key): a 401 goes straight to requestFailed.
    void setRefreshToken(const QString &t) { if (t.isEmpty()) ++m_authGen; m_refreshToken = t; }
    QString refreshToken() const { return m_refreshToken; }   // never log it
    // Extra request headers (a gateway such as Cloudflare Access needs them): applied to every HTTP request this client
    // makes, the websocket handshake included. Empty by default. Values may be secrets: never logged.
    using Headers = QList<QPair<QByteArray, QByteArray>>;
    void setExtraHeaders(const Headers &h) { m_extraHeaders = h; }
    const Headers &extraHeaders() const { return m_extraHeaders; }
    void applyExtraHeaders(QNetworkRequest &req) const;
    // Parses "Name: value" lines (one per line, blank and malformed lines skipped). Names are checked as HTTP tokens.
    static Headers parseHeaderLines(const QString &text);
    // A fresh access token (POST /auth/refresh, once for all waiters). done(false) when there is no refresh token or it failed.
    void refreshAccessToken(std::function<void(bool)> done) { if (m_refreshToken.isEmpty()) return done(false); refreshAccess(std::move(done)); }
    // Server clock minus device clock in ms, smoothed from the HTTP Date header of every reply. 0 until one is seen.
    qint64 skewMs() const { return m_skewMs; }
    // Fire-and-forget safety valve for tests/slow links. Default 20 s.
    void setTimeoutMs(int ms) { m_timeoutMs = ms; }

    // URLs that embed the token as ?token= (what ABS expects for <img>/audio loaders that cannot send headers).
    QUrl coverUrl(const QString &bookId, int width = 0) const;
    QUrl resolveMediaUrl(const QUrl &relative) const;
    // The token-free url a cast device fetches: /public/session/{sessionId}/track/{index} (docs/cast-design.md 2.2). The session id
    // is the only secret in it and it stops working when the session closes.
    QUrl publicTrackUrl(const QString &sessionId, int trackIndex) const;
    // A media url made earlier, with the token it carries replaced by the current one (only for our own server; a url without
    // ?token= is returned as it is). The players ask this at every load, so a refreshed token reaches them (R3P-2).
    QUrl withCurrentToken(const QUrl &url) const;

    void login(const QString &username, const QString &password);
    void ping();
    void fetchLibraries();
    void fetchMe();                              // refreshes the progress cache
    // One batched GET /api/me: every progress row, applied by the caller through the baseline rule. Does not touch the
    // sign-in flow (no progressReady). -> progressPulled, or requestFailed("pull").
    void pullProgress();
    // Records a position that arrived by push (socket) or pull in the cache; -> remoteProgress.
    void noteRemoteProgress(const QString &bookId, const BookProgress &bp);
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
    void syncEbookProgress(const EbookPosition &p);   // same, deciding against the position's baseline instead of lastUpdate
    // Reads one book's progress row (audio and ebook fields). -> progressFetched(status): 200 ok, 404 none, 401/403 auth, 0 unreachable.
    void fetchProgressFor(const QString &bookId, int timeoutMs = 4000);
    // Offline audio: POST /api/session/local (listening time, when listenedSec > 0), then PATCH /api/me/progress/{id}.
    void uploadAudioPosition(const AudioUpload &u);
    BookProgress progressFor(const QString &bookId) const { return m_progress.value(bookId); }
    // "Mark as finished / not finished": PATCH /api/me/progress/{itemId} with isFinished and the position to hold (positionSec/progress
    // for audio, ebookProgress for reading; each -1 = left out). -> finishedDelivered(itemId), or finishedFailed(itemId, retry):
    // retry true for an unreachable server / 5xx / 401 (keep the mark queued), false for a refusal that will not change (404, 400).
    void patchFinished(const QString &itemId, bool finished, double positionSec, double durationSec, double ebookFraction);
    // Raw cover bytes (token sent as header). width 0 = server default size.
    void fetchCover(const QString &bookId, int width = 0);

    // IPlaybackBackend
    void startSession(const QString &bookId) override;
    // As startSession, but gives up after timeoutMs (> 0) instead of the default transfer timeout.
    void startSessionWithin(const QString &bookId, int timeoutMs);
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
    void progressPulled(const QHash<QString, abp::BookProgress> &progress);   // the whole /api/me answer (cache already replaced)
    void progressReset(const QString &bookId);
    void bookmarksReady(const QString &bookId, const QVector<abp::Bookmark> &bookmarks);   // sorted by time
    void ebookReady(const QString &bookId, const QByteArray &epub);
    void ebookBaseline(const QString &bookId, const QString &serverLocation);   // the server's location before a local save (baseline for the pending store)
    void ebookProgressSaved(const QString &bookId);
    void ebookProgressDelivered(const QString &bookId, const QString &location);   // PATCH accepted (also after a sync)
    void ebookProgressFailed(const QString &bookId, const QString &location);      // PATCH or the check before it failed: keep it
    void ebookPositionFetched(const QString &bookId, bool ok);                      // ok false: server unreachable or auth failed
    void ebookPositionSuperseded(const QString &bookId);                           // the server holds a newer position
    void coverFetched(const QString &bookId, int width, const QByteArray &data, const QString &mime);
    void coverFailed(const QString &bookId, int width, bool notFound);   // with requestFailed("cover"); notFound: the server has no cover (HTTP 404)
    void sessionSynced(const QString &sessionId, double positionSec);   // the answer carries the position of the request it belongs to
    void sessionClosed(const QString &sessionId, double positionSec);
    void sessionSyncFailed(const QString &sessionId, bool authFailed);     // a sync could not be delivered (after any reopen attempt)
    void sessionReopened(const QString &sessionId, const QString &newId);  // the server forgot the session (404): a new one carries on
    void tokenRefreshed(const QString &accessToken, const QString &refreshToken);
    void progressFetched(const QString &bookId, int status, const abp::BookProgress &progress);
    void audioPositionUploaded(const QString &bookId, double positionSec, double listenedSec);
    void audioPositionFailed(const QString &bookId, bool authFailed);
    void audioPositionRefused(const QString &bookId);                       // the server refused it for good (4xx other than auth/408/429): retrying is pointless
    void ebookProgressRefused(const QString &bookId, const QString &location);
    // op: "libraries", "items", "item", "me", "sync", "close", "bookmarks", "progress", "cover", "ebook". authFailed = HTTP 401/403.
    void requestFailed(const QString &op, const QString &error, bool authFailed);
    void finishedDelivered(const QString &itemId, bool finished);
    void finishedFailed(const QString &itemId, bool retry);

public:
    // Runs the event loop for at most timeoutMs until every request in flight has finished. Call once
    // on quit, after the final session close, so the last position is not dropped with the process.
    void flushPending(int timeoutMs = 2000);

    static QString connectionProblem(int networkError);   // QNetworkReply::NetworkError -> one user-facing sentence (also ServerProbe)

private:
    int m_inflight = 0;
    struct Result {
        int status = 0;
        QJsonDocument doc;
        QString error;      // empty on success
        bool authFailed = false;
        bool fromAbs = false;   // an auth failure written by Audiobookshelf itself (isAbsAuthFailure)
        QString refreshCookie;  // a refresh_token cookie the reply set (never log it)
        bool gateway = false;   // Cloudflare Access refused the request (authFailed is false then)
        QByteArray raw;     // body bytes (covers); doc is empty for non-JSON
        QString mime;
    };
    using Callback = std::function<void(const Result &)>;
    void send(const QByteArray &verb, const QString &path, const QJsonObject *body, Callback cb, bool auth = true, bool json = true,
              int timeoutMs = 0, const Headers &hdrs = {}, bool retried = false);
    void refreshAccess(std::function<void(bool)> done);
    void noteServerDate(const QByteArray &date, qint64 sentAtMs);
    void doSync(const QString &playerId, double currentSec, double listenedSec, bool allowReopen);
    void doClose(const QString &playerId, double currentSec, double listenedSec, bool allowReopen);
    void reopenAndRetry(const QString &playerId, bool close, double currentSec, double listenedSec);
public:
    // True for an id of a session this client opened (also after a reopen or a close): the server's realtime event for our own
    // sync carries it, and must not be taken for another device (R3P-5).
    bool ownsSession(const QString &serverSessionId) const { return !serverSessionId.isEmpty() && m_ownSessionIds.contains(serverSessionId); }
    // Listening time that failed syncs of this session carried: handed over (and forgotten here) so it can be made durable (R3P-16).
    double takeUnsentListened(const QString &playerId) { return m_unsentListened.take(playerId); }
private:
    QString liveSession(const QString &playerId) const { return m_alias.value(playerId, playerId); }
    QUrl endpoint(const QString &path) const;
    void failOp(const QString &op, const Result &r);
    static bool definiteRefusal(const Result &r);

    QNetworkAccessManager *m_nam;
    // After the gateway (Cloudflare Access) refused us, further requests fail at once for a while, doubling from 10 s to 5 min:
    // sync treats the server as offline instead of hammering the edge. A new credential or any real answer ends it.
    QElapsedTimer m_gwHold;
    int m_gwHoldMs = 0;
    QUrl m_base;
    QString m_token, m_refreshToken;
    Headers m_extraHeaders;
    qint64 m_skewMs = 0;
    bool m_haveSkew = false;
    qint64 m_skewRttMs = 0;   // round trip of the sample m_skewMs came from
    qint64 m_skewAtMs = 0;
    bool m_refreshing = false;
    int m_authGen = 0;   // bumped when the credentials are dropped; a refresh answer from an older generation is ignored
    bool m_refreshRefused = false;   // the last refresh was answered 401/403 (as opposed to failing for network/5xx/429 reasons)
    bool m_lastAuthFromAbs = false;
    int m_lastAuthStatus = 0;
    QString m_deviceId = QStringLiteral("oriel"), m_deviceName = QStringLiteral("oriel"), m_clientVersion = QStringLiteral("0.1");
    QJsonObject deviceInfo() const;
    QJsonObject playBody() const;
    QList<std::function<void(bool)>> m_refreshWaiters;
    QHash<QString, QString> m_sessionBook;   // player-visible session id -> book id
    QHash<QString, QString> m_alias;         // player-visible session id -> the id the server knows now (after a reopen)
    QSet<QString> m_reopening;
    QSet<QString> m_ownSessionIds;           // every session id the server gave us in this run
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
