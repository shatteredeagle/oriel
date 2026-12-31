// SPDX-License-Identifier: MIT
// Shared value types. Owned by the integrator: lanes may ADD fields, never rename/remove.
#pragma once
#include <QString>
#include <QUrl>
#include <QVector>
#include <QObject>

namespace abp {

struct Chapter {
    int index = 0;
    QString title;
    double startSec = 0;   // absolute position in the whole book
    double endSec = 0;
};

struct AudioTrack {        // an ABS book is one or many audio files
    int index = 0;
    double startOffsetSec = 0;  // where this file starts in the whole book
    double durationSec = 0;
    QUrl url;                   // fully resolved, auth included as ABS expects
    QString mime;
    QUrl publicUrl;             // /public/session/{id}/track/{index}: no token, only for a cast device (docs/cast-design.md 2.2); empty offline
};

struct BookSummary {
    QString bookId;
    QString title, author, narrator, series;
    double durationSec = 0;
    QUrl coverUrl;
    double progress = 0;        // 0..1
    bool isFinished = false;
    qint64 addedAt = 0;
    bool hasAudio = true;       // false: an ebook-only item (read it, nothing to play)
    QString ebookFormat;        // "epub", "pdf", ... when ABS has an ebook file for the item, else empty
    double ebookProgress = 0;   // 0..1 reading progress (shown as `progress` when there is no audio)
    QString ebookLocation;      // EPUB CFI of the reading position, "" when never opened
    QString ebookItemId;        // ABS item that holds the ebook: the companion's id, or bookId when this item has the ebook itself
    qint64 lastUpdate = 0;      // ms since epoch (server clock): when the progress last moved; 0 = never opened. "Most recent first" for Continue
};

struct PlaybackSession {
    QString sessionId;          // ABS listening-session id (used for sync/close)
    QString bookId;
    QString title, author, narrator;
    QUrl coverUrl;
    double durationSec = 0;
    double startSec = 0;        // resume point
    QVector<AudioTrack> tracks;
    QVector<Chapter> chapters;
};

// What the player needs from the server. AbsClient implements it; tests use a fake.
class IPlaybackBackend : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    ~IPlaybackBackend() override = default;
    virtual void startSession(const QString &bookId) = 0;                       // -> sessionStarted / sessionFailed
    virtual void syncSession(const QString &sessionId, double currentSec, double listenedSec) = 0;
    virtual void closeSession(const QString &sessionId, double currentSec, double listenedSec) = 0;
signals:
    void sessionStarted(const abp::PlaybackSession &session);
    void sessionFailed(const QString &bookId, const QString &error);
};

} // namespace abp
Q_DECLARE_METATYPE(abp::PlaybackSession)
