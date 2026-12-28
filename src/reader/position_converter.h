// SPDX-License-Identifier: MIT
// PositionConverter: turns a listening position into a reading position and back, for "continue between listening and reading"
// (docs/sync.md). It uses the BookBridge word map of the audiobook and the EPUB the map was built from, in a session of its own
// (a second BookBridgeClient with the same server and cache), so it works for a title that is not loaded in the player or the reader
// and never disturbs what the reader has open.
//
//   toText(token, absId, sec)    audio seconds -> {ok, cfi, chapter}
//   toAudio(token, absId, cfi)   EPUB CFI      -> {ok, sec, chapter}
//
// Both answer through converted(token, result). Where the map has no point near the wanted place (a gap: narration the book does not
// contain, or text that is not narrated) the answer is ok=false with reason "gap" and nothing should move. The tolerance is
// kNearSeconds / kNearChars (alignment.h). Other reasons: "no-server" (BookBridge not configured), "no-word-map", "not-ready" (the
// server is still aligning), "no-epub", "differs" (the EPUB is not the one the map was made for), "bad-cfi", "error".
#pragma once
#include "alignment.h"
#include "bookbridge_client.h"
#include "chapter_document.h"
#include "epub_book.h"
#include "pool_tasks.h"
#include "word_map.h"
#include <QList>
#include <QObject>
#include <QVariantMap>
#include <memory>

namespace abp {

class PositionConverter : public QObject {
    Q_OBJECT
public:
    explicit PositionConverter(QObject *parent = nullptr, QNetworkAccessManager *nam = nullptr);
    ~PositionConverter() override { m_tasks.waitIdle(); }   // pool builds post to `this` (pool_tasks.h)
    BookBridgeClient *client() const { return m_client; }
    // Requests build the chapters they need on a pool thread (the app) instead of inline (default: tests that want the answer at once).
    // The pure conversions below always build inline.
    void setAsyncBuild(bool on) { m_async = on; }

    void toText(const QString &token, const QString &absId, double sec);
    void toAudio(const QString &token, const QString &absId, const QString &cfi);
    // Tests: feed a ready session without a server.
    void useSession(const QString &absId, std::shared_ptr<WordMap> map, std::unique_ptr<EpubBook> book);
    bool hasSession(const QString &absId) const { return m_sess && m_sess->absId == absId; }
    // Pure conversions on a ready session (also what the requests run once the session exists).
    QVariantMap convertToText(const QString &absId, double sec);
    QVariantMap convertToAudio(const QString &absId, const QString &cfi);

signals:
    void converted(const QString &token, const QVariantMap &result);

private:
    struct Request { QString token, absId; bool toText = false; double sec = 0; QString cfi; };
    struct Session {
        QString absId;
        std::shared_ptr<WordMap> map;
        std::shared_ptr<EpubBook> book;   // shared: a chapter build on a pool thread holds it
        std::unique_ptr<Alignment> align;
        QList<std::shared_ptr<ChapterDocument>> docs;
        QString warning;
    };
    void enqueue(const Request &r);
    void startLoad(const QString &absId);
    void finish(const QString &absId, const QVariantMap &failure);
    void runRequest(const Request &r);
    const ChapterDocument *docFor(int spine);
    void attempt(const Request &r);
    static QVariantMap fail(const QString &reason);
    void onManifest();
    void onWordMap(const QString &absId, const QByteArray &json);
    void onEpub(const QString &absId, const QByteArray &epub);

    BookBridgeClient *m_client;
    std::unique_ptr<Session> m_sess;
    QList<Request> m_queue;
    QString m_loading;            // absId being fetched
    std::shared_ptr<WordMap> m_loadingMap;
    bool m_async = false;
    PoolTasks m_tasks;
    bool m_track = false;         // a request is being tried: docFor() notes a chapter it lacks instead of building it
    int m_missing = -1;
    quint64 m_sessGen = 0;        // a chapter built for an earlier session is dropped
};

} // namespace abp
