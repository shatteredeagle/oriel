// SPDX-License-Identifier: MIT
// Offline listening: downloads a book's audio files and cover into the app data dir.
// Resume (HTTP Range), pause/cancel, at most N books at once, atomic finalize (.part then rename),
// size check against what the server reported, free-space check, and a versioned JSON index so state
// survives restarts. No UI dependencies. Tokens are never written to the index or to logs: URLs are
// stored with credentials stripped and auth is added per request by IDownloadSource::authorize().
#pragma once
#include "download_source.h"
#include "storage_info.h"
#include <QElapsedTimer>
#include <QHash>
#include <QNetworkAccessManager>
#include <QSet>
#include <QStringList>
#include <functional>

class QFile;
class QNetworkReply;

namespace abp {

struct DownloadInfo {
    enum State { Queued, Downloading, Paused, Done, Failed };
    QString bookId, title, author, narrator;
    double durationSec = 0;     // sum of the planned tracks, 0 when unknown
    State state = Queued;
    double progress = 0;        // 0..1
    qint64 bytesDone = 0;
    qint64 bytesTotal = 0;
    QString error;
    bool valid = false;
};

class DownloadManager : public QObject {
    Q_OBJECT
public:
    using State = DownloadInfo::State;
    static constexpr int kIndexVersion = 1;

    // rootDir: where index.json and books/ live (created on demand).
    DownloadManager(IDownloadSource *source, const QString &rootDir, QObject *parent = nullptr,
                    QNetworkAccessManager *nam = nullptr);
    ~DownloadManager() override;   // aborts transfers, keeps .part files so a restart resumes

    static QString defaultRootDir();   // $ABP_DATA_DIR/downloads or <AppData>/downloads

    void setMaxConcurrent(int n) { m_maxConcurrent = qMax(1, n); pump(); }
    void setMinFreeBytes(qint64 b) { m_minFree = b; }              // headroom kept free on top of the book
    void setFreeSpaceProvider(std::function<qint64(const QString &)> f) { m_freeSpace = std::move(f); }
    void setAutoResume(bool on) { m_autoResume = on; }             // before the first event-loop turn
    void setStallTimeoutMs(int ms) { m_stallMs = ms; }
    // Transient failures (the network dropped, a 5xx) do not fail a book: it goes back to Queued with its .part file, and is
    // retried after 2 s, 4 s, 8 s ... capped at `maxMs`. When nothing arrives for `giveUpMs` in a row the book stops retrying
    // ("stalled", still Queued, error "Waiting for the network") until retryNow() (a network change, a job wake-up, Wi-Fi back).
    void setRetryTiming(int baseMs, int maxMs, int giveUpMs) { m_retryBase = baseMs; m_retryMax = maxMs; m_giveUpMs = giveUpMs; }
    // Clears every backoff and stall and starts what can start. Safe to call at any time.
    void retryNow();
    void resumeAll();   // after the source became ready: ask for pending plans, then retryNow()
    // True when something is queued or downloading (the Android foreground service lives exactly that long).
    bool hasWork() const;
    // chapters.json stored at download time (empty when the plan had none).
    QVector<Chapter> chapters(const QString &bookId) const;
    // A hold (the Wi-Fi-only policy on a metered network): transfers stop and the books that were downloading go back to
    // Queued (their .part files stay), nothing new starts. Releasing it resumes them from where they stopped.
    void setHold(bool hold);
    bool held() const { return m_hold; }
    QString rootDir() const { return m_root; }
    // Account change (docs/sync.md): stops every transfer and forgets every book WITHOUT touching their files or the index on
    // disk (the caller moves those aside), then reload() reads whatever index.json the caller put in place.
    void releaseAll();
    void reload();
    // Diagnostics/tests only: fetch at most this many bytes of each file (Range: bytes=0-(n-1)) and treat
    // that as the file's size. The result is a truncated file; never enable it in the app. 0 = off.
    void setByteCapForTests(qint64 n) { m_cap = n; }

    // Commands (all by bookId; unknown ids are ignored).
    void enqueue(const QString &bookId);
    void pause(const QString &bookId);
    void resume(const QString &bookId);   // also retries a failed book
    void cancel(const QString &bookId);   // aborts and deletes everything for the book
    void remove(const QString &bookId) { cancel(bookId); }
    // R3P-2: a 401 on a file is not final: `retry` refreshes the access token (done(true) when it did) and the file is asked for
    // once more. Unset: a 401 fails the book as before.
    void setAuthRetry(std::function<void(std::function<void(bool)>)> retry) { m_authRetry = std::move(retry); }

    // Queries
    QStringList bookIds() const { return m_order; }
    DownloadInfo info(const QString &bookId) const;
    bool isDownloaded(const QString &bookId) const;
    qint64 bytesOnDisk() const;
    // Re-checks files of a finished book against the reported sizes; a damaged book becomes Failed.
    bool verify(const QString &bookId);

    // Offline resolution: tracks (and cover) rewritten to file:// when the book is fully downloaded,
    // otherwise the session is returned unchanged.
    PlaybackSession resolveOffline(const PlaybackSession &session) const;
    // A playable session built from the files on disk alone (no server): file:// tracks, no sessionId,
    // no chapters (the caller adds them if it kept some). Empty (no bookId) unless the book is Done and every file checks out.
    PlaybackSession offlineSession(const QString &bookId) const;
    // The finished EPUB of an ebook download (key ebookKey(itemId)); empty unless it is Done and the file checks out.
    QString ebookPath(const QString &itemId) const;
    QUrl localCoverUrl(const QString &bookId) const;
    QString bookDir(const QString &bookId) const;

signals:
    void bookAdded(const QString &bookId);
    void aboutToRemove(const QString &bookId);   // before the files go: a player holding them must let go (R3P-18)
    void bookRemoved(const QString &bookId);
    void bookChanged(const QString &bookId);    // state or progress (progress throttled to ~10/s)
    void finished(const QString &bookId);       // reached Done
    void failed(const QString &bookId, const QString &error);

private:
    struct Track {
        int index = 0;
        double startOffsetSec = 0, durationSec = 0;
        QString mime, fileName;
        QUrl url;
        qint64 sizeBytes = 0;
        QString validator;      // ETag (or Last-Modified) of the bytes in the .part file; sent as If-Range on resume
        qint64 doneBytes = 0;
        bool complete = false;
    };
    struct Book {
        QString id, title, author, narrator;
        QUrl coverUrl;
        QString coverFile;      // relative to the book dir; empty until fetched
        bool coverTried = false;
        State state = DownloadInfo::Queued;
        QString error;
        qint64 addedAt = 0;
        bool planPending = false;
        quint64 seq = 0;        // enqueue order, for the scheduler
        QVector<Track> tracks;
        // runtime
        QNetworkReply *reply = nullptr;
        QFile *file = nullptr;
        int cur = -1;           // track being fetched, -2 = cover
        bool retriedFull = false;
        bool replanned = false;     // the sizes in the plan did not match what the server sent: asked for a new plan once
        bool authRetried = false;   // one token refresh per file (R3P-2)
        int retries = 0;            // consecutive transient failures without receiving data
        qint64 notBefore = 0;       // ms since epoch: do not start before (backoff)
        qint64 firstFailAt = 0;     // ms since epoch of the first failure in the current streak
        bool stalled = false;       // gave up retrying; waits for retryNow()
        bool headerChecked = false;
        qint64 existing = 0;    // bytes already in the .part file when the request started
        QElapsedTimer lastEmit;
    };

    Book *find(const QString &id) const { return m_books.value(id, nullptr); }
    QString trackPath(const Book &b, const Track &t) const;
    static QString safeName(const QString &id);
    static QUrl stripCredentials(QUrl u);
    static QString scrub(QString s);

    void load();
    void save();
    void sizeFromDisk(Book &b);
    void onPlan(const DownloadPlan &plan);
    void onPlanFailed(const QString &id, const QString &err);
    void pump();
    int activeCount() const;
    void startBook(Book &b);
    void next(Book &b);
    void startTransfer(Book &b, const QUrl &url, const QString &partPath, qint64 expected);
    void onReadyRead(Book &b);
    void onFinished(Book &b);
    void finishTrack(Book &b);
    void fail(Book &b, const QString &msg);
    void transientFail(Book &b, const QString &why);
    void saveChaptersFile(const QString &bookId, const QVector<Chapter> &chapters) const;
    void setState(Book &b, State s, const QString &err = {});
    void stopTransfer(Book &b);
    qint64 bytesTotal(const Book &b) const;
    qint64 bytesDone(const Book &b) const;
    DownloadInfo infoOf(const Book &b) const;
    void emitProgress(Book &b, bool force);
    bool enoughSpace(Book &b);
    qint64 remainingBytes(const Book &b) const;

    IDownloadSource *m_source;
    QString m_root;
    bool m_hold = false;
    QNetworkAccessManager *m_nam;
    bool m_ownNam = false;
    QHash<QString, Book *> m_books;   // pointers stay valid while transfers hold them
    QStringList m_order;
    QSet<QString> m_candidates;       // superset of the books in state Queued: pump() scans these, not every book
    int m_active = 0;                 // books in state Downloading (kept by setState)
    quint64 m_nextSeq = 0;
    int m_maxConcurrent = 2;
    qint64 m_minFree = 64LL * 1024 * 1024;
    int m_stallMs = 30000;
    int m_retryBase = 2000, m_retryMax = 60000, m_giveUpMs = 15 * 60 * 1000;
    qint64 m_cap = 0;
    std::function<void(std::function<void(bool)>)> m_authRetry;
    bool m_autoResume = true;
    std::function<qint64(const QString &)> m_freeSpace;
};

} // namespace abp
