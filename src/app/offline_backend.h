// SPDX-License-Identifier: MIT
// The playback backend the player talks to: AbsClient, plus offline playback.
//
// Online: starts the server session, then swaps the track urls for the downloaded files when the
// book is fully downloaded (DownloadManager::resolveOffline), so playback never touches the network
// while progress still syncs. Server unreachable: a downloaded book still starts, from the files
// alone, as a session with an "offline:" id. Its position is remembered locally and its sync/close
// calls stay local (nothing is sent to the server for it).
#pragma once
#include "api/abs_client.h"
#include "downloads/download_manager.h"
#include <QHash>
#include <QPointer>
#include <QSettings>

namespace abp {

class AudioPositionSync;

class OfflineBackend : public IPlaybackBackend {
    Q_OBJECT
public:
    // `settings` (optional, must outlive this) keeps the local resume position of offline sessions.
    OfflineBackend(AbsClient *client, DownloadManager *downloads, QSettings *settings, QObject *parent = nullptr);

    void startSession(const QString &bookId) override;
    void syncSession(const QString &sessionId, double currentSec, double listenedSec) override;
    void closeSession(const QString &sessionId, double currentSec, double listenedSec) override;

    // Queues positions the server did not accept (offline sessions and failed syncs) and reconciles them before a book
    // starts. Optional: without it offline positions stay in the QSettings and are never uploaded.
    void setAudioSync(AudioPositionSync *sync);

    // Close requests sent to the server that have not been answered yet (the app waits for them on exit).
    // The account changes: answers still to come belong to the old one and must not touch the stores of the next (R3P-7).
    void forgetLive() { m_live.clear(); }
    int pendingCloses() const { return m_pendingCloses; }
    static bool isOfflineId(const QString &sessionId) { return sessionId.startsWith(QLatin1String("offline:")); }

private:
    void onStarted(const PlaybackSession &s);
    void onFailed(const QString &bookId, const QString &error);
    bool startOffline(const QString &bookId);
    QString chaptersFile(const QString &bookId) const;
    void saveChapters(const PlaybackSession &s) const;
    QVector<Chapter> loadChapters(const QString &bookId) const;

    struct Live { QString book, title, author; double duration = 0, lastPos = 0, startSec = 0; };
    QPointer<AudioPositionSync> m_sync;
    QHash<QString, Live> m_live;   // session id -> what the queue needs when a sync fails
    QPointer<AbsClient> m_client;
    QPointer<DownloadManager> m_dl;
    QSettings *m_settings;
    int m_pendingCloses = 0;
    qint64 m_serverDownAtMs = 0;   // when a downloaded book last found the server silent (R3P-12)
};

} // namespace abp
