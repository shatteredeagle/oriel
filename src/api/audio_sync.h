// SPDX-License-Identifier: MIT
// Delivers queued audio positions (AudioPendingStore) to Audiobookshelf: on reconnect, after sign-in, every 60 s, and
// before a book starts. Per book it reads the server's progress row and applies the baseline rule
// (AudioPendingStore::resolve), then uploads (POST /api/session/local for listening time, PATCH for the position),
// adopts the server's position, or notes that both already agree.
#pragma once
#include "abs_client.h"
#include "audio_pending.h"
#include <QSet>
#include <QTimer>

namespace abp {

class AudioPositionSync : public QObject {
    Q_OBJECT
public:
    AudioPositionSync(AbsClient *client, const QString &file, QObject *parent = nullptr);
    AudioPendingStore *store() const { return m_store; }
    void setIntervalMs(int ms) { m_timer.setInterval(ms); }

    bool hasPending(const QString &bookId) const { return m_store->get(bookId).needsUpload(); }
    void syncAll();                       // every dirty book; no-op while signed out
    void syncBook(const QString &bookId); // -> bookSettled(bookId) when this attempt is over, whatever the outcome

signals:
    // Both sides moved since the baseline. `significant`: more than 60 s apart, show the one-line notice.
    void conflictResolved(const QString &bookId, bool localWon, double usedSec, double otherSec, qint64 otherAtMs, bool significant);
    void positionAdopted(const QString &bookId, double sec);   // the server's position replaced ours
    void bookSettled(const QString &bookId);

private:
    void onFetched(const QString &bookId, int status, const BookProgress &bp);
    void settle(const QString &bookId);
    void upload(const AudioPosition &p, double positionSec, bool patch);

    AbsClient *m_client;
    AudioPendingStore *m_store;
    QSet<QString> m_busy;
    QTimer m_timer;
};

} // namespace abp
