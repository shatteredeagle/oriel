// SPDX-License-Identifier: MIT
// Audio listening positions that Audiobookshelf has not accepted yet, kept on disk (A1a, docs/mobile/android-design.md
// section 8). One entry per book: the local position, the position the server held when we last agreed with it (the
// BASELINE), and the listening time of an offline session. The conflict rule compares the server's value with the
// baseline, never the shared `lastUpdate` clock, so another device's ebook page turn or a wrong device clock cannot
// make a real listening position look stale. No tokens: ids, seconds, titles.
#pragma once
#include <QHash>
#include <QObject>
#include <QStringList>

namespace abp {

struct AudioPosition {
    QString id;                    // library item id
    double positionSec = 0;
    double durationSec = 0;
    qint64 savedAt = 0;            // recency of the position (the server's own last-update time for an adopted one), for "last played"
    qint64 touchedAt = 0;          // device clock: when this entry was last adopted, recorded or confirmed; the 90 day retention counts from here
    double baseSec = 0;            // what the server held when we last agreed with it
    bool baseKnown = false;
    bool dirty = false;            // positionSec not yet accepted by the server
    // Offline listening session (uploaded through POST /api/session/local). listenedSec is cumulative for sessionId,
    // so a repeated upload is idempotent.
    QString sessionId;
    qint64 startedAt = 0;
    double startSec = 0;
    double listenedSec = 0;
    bool listenedDirty = false;
    QString title, author;
    // The losing side of the last real conflict, kept for 7 days so nothing is lost silently.
    double altSec = -1;
    qint64 altAt = 0;              // when the alternate was recorded (device clock)
    bool altIsLocal = false;       // true: the alternate is this device's position
    bool needsUpload() const { return dirty || listenedDirty; }
};

struct AudioResolution {
    enum Action { Upload, Adopt, Synced } action = Upload;   // send ours / take the server's / already equal
    bool conflict = false;         // both sides moved since the baseline
    bool significant = false;      // conflict and the two differ by more than 60 s: tell the user
    bool localWins = false;        // meaningful for conflicts
    double usedSec = 0, otherSec = 0;
    qint64 otherAtMs = 0;          // server clock for a server alternate, device clock for a local one
};

class AudioPendingStore : public QObject {
    Q_OBJECT
public:
    static constexpr int kVersion = 1;
    static constexpr qint64 kAltKeepMs = 7LL * 24 * 3600 * 1000;
    explicit AudioPendingStore(const QString &file, QObject *parent = nullptr);

    AudioPosition get(const QString &id) const { return m_all.value(id); }
    bool has(const QString &id) const { return m_all.contains(id); }
    QStringList dirtyIds() const;                         // entries with something to upload
    int size() const { return m_all.size(); }

    // Remembers what the server holds for a book (play response, accepted sync, fetched progress). Kept in
    // memory until an entry has to be written, and applied to an existing entry that has no baseline yet.
    void noteServerValue(const QString &id, double sec);
    // Local position changed and the server has not accepted it: durable immediately. `listenedDelta` is offline
    // listening time (0 for failed online syncs: the client carries those itself).
    void record(const QString &id, double positionSec, double durationSec, qint64 nowMs, double listenedDelta = 0,
                const QString &title = {}, const QString &author = {});
    // Starts the listening session that offline playback accumulates into (reuses an unsent one).
    void beginSession(const QString &id, double startSec, qint64 nowMs);
    // The server accepted `positionSec` (and `listenedSec` of the session). Clears only what is still equal.
    void markUploaded(const QString &id, double positionSec, double listenedSec);
    // The server holds `sec` and it is the truth (we took it, or both agree).
    void adopt(const QString &id, double sec, qint64 nowMs, bool persist = true);
    // Like adopt, but with the recency stamp apart from the device clock `nowMs` (R3P-3: a server time must not drive the retention).
    void adopt(const QString &id, double sec, qint64 recencyMs, qint64 nowMs, bool persist);
    // The server accepted `sec` for a sync that was sent earlier. A newer unsynced local move stays; only the baseline follows.
    void acknowledge(const QString &id, double sec, qint64 nowMs);
    // The last position the server is known to hold: the entry's baseline, else what was seen this run. False: never seen.
    bool knownServerValue(const QString &id, double *sec) const;
    void flush() { if (m_dirtyFile) save(); }   // after a batch of adopt(..., false)
    void setAlternate(const QString &id, double sec, qint64 atMs, bool isLocal, qint64 nowMs);
    void drop(const QString &id);
    // Forgets everything in memory and reads the file again (the account owning the file changed; see OrielCore).
    void reload() { m_all.clear(); m_seen.clear(); m_dirtyFile = false; load(); }

    // Pure decision. `serverFound` false: the server has no progress row. skewMs = server clock minus device clock.
    static AudioResolution resolve(const AudioPosition &local, bool serverFound, double serverSec, qint64 serverLastUpdate, qint64 skewMs);

private:
    void load();
    void save() const;
    AudioPosition &entry(const QString &id);
    QString m_file;
    QHash<QString, AudioPosition> m_all;
    QHash<QString, double> m_seen;   // id -> last server value, memory only
    mutable bool m_dirtyFile = false;
};

} // namespace abp
