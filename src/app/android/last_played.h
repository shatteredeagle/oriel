// SPDX-License-Identifier: MIT
// The last book played, kept on disk by the core (writer only) so that a cold start (media button, Android Auto
// "resume", reboot) can offer "continue" without any Activity and without playing anything. The file is
// <dataDir>/lastplayed.json: {"bookId","title","author","positionSec","durationSec","savedAt"} (no tokens, no urls).
// Java reads the same file directly (CoreHost.lastPlayed) so it works before the core is ready; the audio position
// queue (audio-positions.json) is the fallback when this file is missing.
#pragma once
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QTimer>

namespace abp {

class PlayerController;

struct LastPlayedInfo {
    QString bookId, title, author;
    double positionSec = 0, durationSec = 0;
    qint64 savedAtMs = 0;
    bool isValid() const { return !bookId.isEmpty(); }
};

class LastPlayedTracker : public QObject {
    Q_OBJECT
public:
    static constexpr int kIntervalMs = 15000;
    // `player` must outlive this; `dataDir` is where lastplayed.json lives. `writable` false: never writes (read-only core).
    LastPlayedTracker(PlayerController *player, const QString &dataDir, bool writable, QObject *parent = nullptr);

    // The record on disk; falls back to the newest entry of <dataDir>/downloads/audio-positions.json. Invalid when none.
    static LastPlayedInfo load(const QString &dataDir);
    static QString filePath(const QString &dataDir);
    LastPlayedInfo current() const { return m_cur; }
    // Writes now (a no-op without a loaded book, so a stop never erases the record).
    void flush();
    // Test and harness hook: record a book without a player.
    void record(const LastPlayedInfo &info);
    // Account change: forget the book in memory and read what the files in place now say (none for an account without one).
    void reload() { m_cur = load(m_dir); }

private:
    void capture();
    void write();
    PlayerController *m_player;
    QString m_dir;
    bool m_writable;
    LastPlayedInfo m_cur;
    QTimer m_timer;
};

} // namespace abp
