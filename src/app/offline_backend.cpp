// SPDX-License-Identifier: MIT
#include "offline_backend.h"
#include "api/audio_sync.h"
#include <QDateTime>
#include <QTimer>
#include <memory>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace abp {

OfflineBackend::OfflineBackend(AbsClient *client, DownloadManager *downloads, QSettings *settings, QObject *parent)
    : IPlaybackBackend(parent), m_client(client), m_dl(downloads), m_settings(settings)
{
    connect(client, &IPlaybackBackend::sessionStarted, this, &OfflineBackend::onStarted);
    connect(client, &IPlaybackBackend::sessionFailed, this, &OfflineBackend::onFailed);
    connect(client, &AbsClient::sessionClosed, this, [this] { m_pendingCloses = qMax(0, m_pendingCloses - 1); });
    connect(client, &AbsClient::requestFailed, this, [this](const QString &op, const QString &, bool) {
        if (op == QLatin1String("close")) m_pendingCloses = qMax(0, m_pendingCloses - 1);
    });
}

void OfflineBackend::setAudioSync(AudioPositionSync *sync)
{
    m_sync = sync;
    if (!sync) return;
    AudioPendingStore *st = sync->store();
    // An online sync the server accepted: its position is now the server's, and the baseline for later conflicts.
    // The answer carries the position of the request it belongs to, not "the newest one handed to syncSession" (R3P-5).
    auto accepted = [this, st](const QString &id, double pos) {
        const auto it = m_live.constFind(id);
        if (it == m_live.constEnd()) return;
        st->acknowledge(it->book, pos, QDateTime::currentMSecsSinceEpoch());
    };
    connect(m_client, &AbsClient::sessionSynced, this, accepted);
    connect(m_client, &AbsClient::sessionClosed, this, [this, accepted](const QString &id, double pos) { accepted(id, pos); m_live.remove(id); });
    // A sync that did not land (offline, 401, session gone and not reopenable): the position goes to the durable queue, and so does
    // the listening time the client could not deliver (R3P-16: it used to live in memory only).
    connect(m_client, &AbsClient::sessionSyncFailed, this, [this, st](const QString &id, bool) {
        const auto it = m_live.constFind(id);
        if (it == m_live.constEnd()) return;
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        const double unsent = m_client ? m_client->takeUnsentListened(id) : 0.0;
        if (unsent > 0) st->beginSession(it->book, it->startSec, now);   // reuses an unsent session
        st->record(it->book, it->lastPos, it->duration, now, unsent, it->title, it->author);
    });
}

void OfflineBackend::startSession(const QString &bookId)
{
    // A downloaded book never waits long for a silent server (R3P-12): after a recent failure it starts from its files
    // at once, otherwise the progress fetch and /play get short limits. The queue carries the position to the server.
    const bool local = m_dl && m_dl->isDownloaded(bookId);
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (local && m_client->hasToken() && m_serverDownAtMs > 0 && now - m_serverDownAtMs < 60000 && startOffline(bookId)) return;
    const int playMs = local ? 3000 : 0;
    if (!m_sync || !m_client->hasToken() || !m_sync->hasPending(bookId)) return m_client->startSessionWithin(bookId, playMs);
    // A position is waiting: settle it against the server first, so /play answers with the merged value.
    auto done = std::make_shared<bool>(false);
    auto go = [this, bookId, done, playMs] { if (*done) return; *done = true; if (m_client) m_client->startSessionWithin(bookId, playMs); };
    auto *ctx = new QObject(this);
    connect(m_sync, &AudioPositionSync::bookSettled, ctx, [ctx, bookId, go](const QString &id) { if (id == bookId) { ctx->deleteLater(); go(); } });
    QTimer::singleShot(local ? 2000 : 6000, ctx, [ctx, go] { ctx->deleteLater(); go(); });
    m_sync->syncBook(bookId);
}

void OfflineBackend::onStarted(const PlaybackSession &s)
{
    m_serverDownAtMs = 0;
    if (m_sync && !isOfflineId(s.sessionId)) {
        m_live.insert(s.sessionId, {s.bookId, s.title, s.author, s.durationSec, s.startSec, s.startSec});
        m_sync->store()->noteServerValue(s.bookId, s.startSec);   // what the server holds now: the baseline
    }
    if (!m_dl || !m_dl->isDownloaded(s.bookId)) {
        emit sessionStarted(s);
        return;
    }
    saveChapters(s);   // lets the book start with its chapters when the server is not there
    emit sessionStarted(m_dl->resolveOffline(s));
}

bool OfflineBackend::startOffline(const QString &bookId)
{
    if (!m_dl) return false;
    PlaybackSession s = m_dl->offlineSession(bookId);
    if (s.bookId.isEmpty()) return false;
    s.sessionId = QStringLiteral("offline:") + bookId;
    s.chapters = loadChapters(bookId);
    if (m_sync) {
        AudioPendingStore *st = m_sync->store();
        const AbsClient *cl = m_client;
        if (!st->has(bookId) && cl && !cl->progressFor(bookId).id.isEmpty()) st->noteServerValue(bookId, cl->progressFor(bookId).currentSec);
        const AudioPosition known = st->get(bookId);
        if (known.savedAt > 0 || known.dirty) s.startSec = known.positionSec;
        else if (m_settings) s.startSec = m_settings->value(QStringLiteral("offline/position/") + bookId, 0.0).toDouble();
        st->beginSession(bookId, s.startSec, QDateTime::currentMSecsSinceEpoch());
        m_live.insert(s.sessionId, {bookId, s.title, s.author, s.durationSec, s.startSec, s.startSec});
    } else if (m_settings) {
        s.startSec = m_settings->value(QStringLiteral("offline/position/") + bookId, 0.0).toDouble();
    }
    emit sessionStarted(s);
    return true;
}

void OfflineBackend::onFailed(const QString &bookId, const QString &error)
{
    if (m_dl && m_dl->isDownloaded(bookId)) m_serverDownAtMs = QDateTime::currentMSecsSinceEpoch();
    if (startOffline(bookId)) return;
    emit sessionFailed(bookId, error);
}

void OfflineBackend::syncSession(const QString &id, double cur, double listened)
{
    if (!isOfflineId(id)) {
        if (m_live.contains(id)) m_live[id].lastPos = cur;
        return m_client->syncSession(id, cur, listened);
    }
    if (m_sync) {
        const Live l = m_live.value(id, Live{id.mid(8), {}, {}, 0, 0});
        m_sync->store()->record(l.book, cur, l.duration, QDateTime::currentMSecsSinceEpoch(), listened, l.title, l.author);
    } else if (m_settings) {
        m_settings->setValue(QStringLiteral("offline/position/") + id.mid(8), cur);
    }
}

void OfflineBackend::closeSession(const QString &id, double cur, double listened)
{
    if (!isOfflineId(id)) {
        ++m_pendingCloses;
        const auto it = m_live.find(id);
        if (it != m_live.end()) {
            it->lastPos = cur;
            // Written first, marked uploaded when the server answers: a close that fails late (after a sign-out, an unreachable
            // server) can then no longer land in a store that belongs to somebody else (R3P-7).
            if (m_sync) m_sync->store()->record(it->book, cur, it->duration, QDateTime::currentMSecsSinceEpoch(), 0, it->title, it->author);
        }
        return m_client->closeSession(id, cur, listened);
    }
    syncSession(id, cur, listened);
    m_live.remove(id);
}

QString OfflineBackend::chaptersFile(const QString &bookId) const
{
    return m_dl ? QDir(m_dl->bookDir(bookId)).filePath(QStringLiteral("chapters.json")) : QString();
}

void OfflineBackend::saveChapters(const PlaybackSession &s) const
{
    if (s.chapters.isEmpty()) return;
    QJsonArray a;
    for (const Chapter &c : s.chapters)
        a.append(QJsonObject{{"title", c.title}, {"start", c.startSec}, {"end", c.endSec}});
    QSaveFile f(chaptersFile(s.bookId));
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(a).toJson(QJsonDocument::Compact));
        f.commit();
    }
}

QVector<Chapter> OfflineBackend::loadChapters(const QString &bookId) const
{
    QVector<Chapter> out;
    QFile f(chaptersFile(bookId));
    if (!f.open(QIODevice::ReadOnly)) return out;
    for (const QJsonValue &v : QJsonDocument::fromJson(f.readAll()).array()) {
        const QJsonObject o = v.toObject();
        Chapter c;
        c.index = out.size();
        c.title = o.value("title").toString();
        c.startSec = o.value("start").toDouble();
        c.endSec = o.value("end").toDouble();
        out.append(c);
    }
    return out;
}

} // namespace abp
