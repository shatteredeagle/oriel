// SPDX-License-Identifier: MIT
#include "audio_sync.h"
#include <QDateTime>

namespace abp {

AudioPositionSync::AudioPositionSync(AbsClient *client, const QString &file, QObject *parent)
    : QObject(parent), m_client(client), m_store(new AudioPendingStore(file, this))
{
    connect(m_client, &AbsClient::progressFetched, this, &AudioPositionSync::onFetched);
    connect(m_client, &AbsClient::audioPositionUploaded, this, [this](const QString &id, double pos, double listened) {
        m_store->markUploaded(id, pos, listened);
        settle(id);
    });
    connect(m_client, &AbsClient::audioPositionFailed, this, [this](const QString &id, bool) { settle(id); });
    connect(m_client, &AbsClient::loginSucceeded, this, [this] { syncAll(); });
    connect(m_client, &AbsClient::progressReady, this, [this] { syncAll(); });   // sign-in restore, library refresh: the server is reachable
    m_timer.setInterval(60000);
    connect(&m_timer, &QTimer::timeout, this, &AudioPositionSync::syncAll);
    m_timer.start();
}

void AudioPositionSync::syncAll()
{
    if (!m_client->hasToken()) return;
    for (const QString &id : m_store->dirtyIds()) syncBook(id);
}

void AudioPositionSync::syncBook(const QString &bookId)
{
    if (!m_client->hasToken() || !m_store->get(bookId).needsUpload() || m_busy.contains(bookId)) {
        emit bookSettled(bookId);
        return;
    }
    m_busy.insert(bookId);
    m_client->fetchProgressFor(bookId);
}

void AudioPositionSync::settle(const QString &bookId)
{
    if (m_busy.remove(bookId)) emit bookSettled(bookId);
}

void AudioPositionSync::upload(const AudioPosition &p, double positionSec, bool patch)
{
    AudioUpload u;
    u.bookId = p.id;
    u.positionSec = positionSec;
    u.durationSec = p.durationSec;
    u.listenedSec = p.listenedDirty ? p.listenedSec : 0;
    u.sessionId = p.sessionId;
    u.startedAtMs = p.startedAt;
    u.startSec = p.startSec;
    u.title = p.title;
    u.author = p.author;
    u.patchPosition = patch;
    m_client->uploadAudioPosition(u);
}

void AudioPositionSync::onFetched(const QString &bookId, int status, const BookProgress &bp)
{
    if (!m_busy.contains(bookId)) return;          // somebody else's request (the UI, the ebook path)
    if (status != 200 && status != 404) return settle(bookId);   // unreachable or signed out: stay queued, retry later
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    AudioPosition p = m_store->get(bookId);
    if (!p.needsUpload()) return settle(bookId);
    const bool found = status == 200;
    if (!p.dirty) {   // only listening time is queued: the server's position stays as it is
        if (!p.listenedDirty) return settle(bookId);
        return upload(p, found ? bp.currentSec : p.positionSec, !found);
    }
    const AudioResolution r = AudioPendingStore::resolve(p, found, bp.currentSec, bp.lastUpdate, m_client->skewMs());
    if (r.conflict) {
        // Nothing is lost silently: the loser stays on disk for 7 days.
        m_store->setAlternate(bookId, r.otherSec, r.otherAtMs, !r.localWins, now);
        emit conflictResolved(bookId, r.localWins, r.usedSec, r.otherSec, r.otherAtMs, r.significant);
    }
    switch (r.action) {
    case AudioResolution::Upload:
        return upload(p, p.positionSec, true);
    case AudioResolution::Adopt:
        m_store->adopt(bookId, r.usedSec, now);
        emit positionAdopted(bookId, r.usedSec);
        if (p.listenedDirty) return upload(m_store->get(bookId), r.usedSec, false);   // keep the listening time
        return settle(bookId);
    case AudioResolution::Synced:
        m_store->adopt(bookId, r.usedSec, now);
        if (p.listenedDirty) return upload(m_store->get(bookId), r.usedSec, false);
        return settle(bookId);
    }
}

} // namespace abp
