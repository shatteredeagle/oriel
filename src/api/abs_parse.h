// SPDX-License-Identifier: MIT
// Pure JSON -> value-type parsing for Audiobookshelf responses. No I/O, no token handling.
#pragma once
#include "types.h"
#include <QHash>
#include <QJsonObject>

namespace abp {

struct LibraryInfo {
    QString id, name, mediaType;
};

struct BookProgress {
    double progress = 0;      // 0..1
    double currentSec = 0;
    bool isFinished = false;
    QString id;               // mediaProgress id, needed for DELETE /api/me/progress/{id}
    double ebookProgress = 0; // 0..1
    QString ebookLocation;    // EPUB CFI, e.g. "epubcfi(/6/14!/4/2/4/1:17)"
    qint64 lastUpdate = 0;    // server clock, ms since epoch; 0 = unknown
    QString sessionId;        // realtime event only: the playback session that caused the update (empty: unknown, or not from a session)
};

struct Bookmark {
    QString bookId;
    QString title;
    double timeSec = 0;       // ABS identifies a bookmark by (item, time)
    qint64 createdAt = 0;     // ms since epoch
};

struct BookDetail {
    BookSummary summary;
    QString description;
    QVector<Chapter> chapters;
    QVector<AudioTrack> tracks;   // url holds the *relative* contentUrl until AbsClient resolves it
};

namespace parse {
// coverUrl and progress are not filled here (they depend on server/token/user).
BookSummary bookSummary(const QJsonObject &libraryItem);
QVector<LibraryInfo> libraries(const QJsonObject &root);
QHash<QString, BookProgress> mediaProgress(const QJsonArray &arr);   // keyed by libraryItemId; podcast episodes skipped
QVector<Chapter> chapters(const QJsonArray &arr);
QVector<Bookmark> bookmarks(const QJsonArray &arr);                  // /api/me "bookmarks", all items
Bookmark bookmark(const QJsonObject &o);
BookDetail itemDetail(const QJsonObject &expandedItem);
// Audiobookshelf stores descriptions as HTML: paragraphs and line breaks become newlines, other tags go, entities are decoded.
QString plainDescription(const QString &html);
// Track urls stay relative to the server.
PlaybackSession playbackSession(const QJsonObject &session);
} // namespace parse
} // namespace abp
