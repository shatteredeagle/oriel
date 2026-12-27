// SPDX-License-Identifier: MIT
#include "audio_sync.h"
#include <QDateTime>
#include <cmath>

namespace abp {

AudioPositionSync::AudioPositionSync(AbsClient *client, const QString &file, QObject *parent)
    : QObject(parent), m_client(client), m_store(new AudioPendingStore(file, this))
{
    connect(m_client, &AbsClient::progressFetched, this, &AudioPositionSync::onFetched);
    connect(m_client, &AbsClient::audioPositionUploaded, this, [this](const QString &id, double pos, double listened) {
        qInfo("sync: queue book=%s uploaded position %.1f", qPrintable(id), pos);
        m_store->markUploaded(id, pos, listened);
        emit positionUploaded(id, pos);
        settle(id);
    });
    connect(m_client, &AbsClient::audioPositionFailed, this, [this](const QString &id, bool) { settle(id); });
    // The server will never take this entry (item deleted, payload refused): drop it, or it is retried for the life of the
    // process and blocks "Sync now, then sign out" (R3P-15).
    connect(m_client, &AbsClient::audioPositionRefused, this, [this](const QString &id) {
        qWarning("sync: queue book=%s refused by the server for good, dropped", qPrintable(id));
        m_store->drop(id);
        emit entryDropped(id);
    });
    connect(m_client, &AbsClient::loginSucceeded, this, [this] { syncAll(); });   // the store holds only this account's queue (OrielCore::bindAccount)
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
    if (m_busy.contains(bookId)) return;   // a caller waiting for the upload gets the real bookSettled when this one ends (R3P-6)
    if (!m_client->hasToken() || !m_store->get(bookId).needsUpload()) {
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

AudioPositionSync::RemoteResult AudioPositionSync::applyRemote(const QString &bookId, double serverSec, qint64 serverLastUpdate, const char *source,
                                                               bool playing, double liveSec, bool persist)
{
    RemoteResult out;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const AudioPosition p = m_store->get(bookId);
    double known = 0;
    const bool haveKnown = m_store->knownServerValue(bookId, &known);
    out.usedSec = p.positionSec;
    auto log = [&](const char *outcome, bool quiet = false) {
        if (quiet) { qDebug("sync: %s book=%s -> %s", source, qPrintable(bookId), outcome); return; }
        qInfo("sync: %s book=%s local=%.1f server=%.1f base=%s -> %s", source, qPrintable(bookId), playing ? liveSec : p.positionSec, serverSec,
              haveKnown ? qPrintable(QString::number(known, 'f', 1)) : "?", outcome);
    };
    if (playing) {
        // The live position is the truth on this device. An event equal to what we last sent is our own echo.
        if (haveKnown && std::fabs(known - serverSec) <= 1.0) { log("echo, ignored", true); return out; }
        out.action = RemoteResult::AlternateOnly;
        out.otherSec = serverSec;
        out.usedSec = liveSec;
        out.localWon = true;
        out.conflict = true;
        out.significant = std::fabs(liveSec - serverSec) > 60.0;
        m_store->setAlternate(bookId, serverSec, serverLastUpdate, false, now);
        log("playing here, kept as alternate");
        if (out.significant) emit conflictResolved(bookId, true, liveSec, serverSec, serverLastUpdate, true);
        return out;
    }
    if (!p.dirty) {   // nothing unsynced to protect: the server's position is the truth (a queued listening time stays queued)
        const bool same = p.baseKnown && std::fabs(p.baseSec - serverSec) <= 1.0 && std::fabs(p.positionSec - serverSec) <= 1.0;
        if (same) {
            log("no change", true);
            return out;
        }
        if (!m_store->has(bookId) && serverSec <= 1.0) { log("nothing to adopt", true); return out; }
        // Stamp with the server's own last-update time so "last played" ranks adopted books by recency, not by arrival order.
        // The recency is the server's time moved onto the device clock; the retention (touchedAt) is always the device clock.
        const qint64 recency = serverLastUpdate > 0 ? std::min(serverLastUpdate - m_client->skewMs(), now) : now;
        m_store->adopt(bookId, serverSec, recency, now, persist);
        out.action = RemoteResult::Adopted;
        out.usedSec = serverSec;
        log("adopted (no local move)");
        emit positionAdopted(bookId, serverSec);
        return out;
    }
    const AudioResolution r = AudioPendingStore::resolve(p, true, serverSec, serverLastUpdate, m_client->skewMs());
    out.conflict = r.conflict;
    out.significant = r.significant;
    out.localWon = r.localWins;
    out.usedSec = r.usedSec;
    out.otherSec = r.otherSec;
    if (r.conflict) {
        m_store->setAlternate(bookId, r.otherSec, r.otherAtMs, !r.localWins, now);
        emit conflictResolved(bookId, r.localWins, r.usedSec, r.otherSec, r.otherAtMs, r.significant);
    }
    switch (r.action) {
    case AudioResolution::Upload:
        out.action = RemoteResult::KeptLocal;
        log(r.conflict ? "conflict, local is later: keeping ours, uploading" : "server unchanged: keeping ours, uploading");
        syncBook(bookId);
        break;
    case AudioResolution::Adopt:
        m_store->adopt(bookId, r.usedSec, now, persist);
        out.action = RemoteResult::Adopted;
        log(r.conflict ? "conflict, server is later: adopted theirs" : "adopted (only the server moved)");
        emit positionAdopted(bookId, r.usedSec);
        break;
    case AudioResolution::Synced:
        m_store->adopt(bookId, r.usedSec, now, persist);
        log("both already agree");
        if (p.listenedDirty) syncBook(bookId);
        break;
    }
    return out;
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
    qInfo("sync: queue book=%s local=%.1f server=%s -> %s%s", qPrintable(bookId), p.positionSec,
          found ? qPrintable(QString::number(bp.currentSec, 'f', 1)) : "none",
          r.action == AudioResolution::Upload ? "upload" : r.action == AudioResolution::Adopt ? "adopt server" : "already equal",
          r.conflict ? (r.localWins ? " (conflict, local later)" : " (conflict, server later)") : "");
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
