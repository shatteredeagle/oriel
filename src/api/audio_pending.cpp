// SPDX-License-Identifier: MIT
#include "audio_pending.h"
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QUuid>
#include <cmath>

namespace abp {

static constexpr qint64 kKeepSyncedMs = 90LL * 24 * 3600 * 1000;
static bool close1(double a, double b) { return std::fabs(a - b) <= 1.0; }

AudioPendingStore::AudioPendingStore(const QString &file, QObject *parent) : QObject(parent), m_file(file) { load(); }

AudioPosition &AudioPendingStore::entry(const QString &id)
{
    auto it = m_all.find(id);
    if (it == m_all.end()) {
        AudioPosition p;
        p.id = id;
        if (m_seen.contains(id)) { p.baseSec = m_seen.value(id); p.baseKnown = true; }
        it = m_all.insert(id, p);
    }
    return *it;
}

QStringList AudioPendingStore::dirtyIds() const
{
    QStringList out;
    for (const AudioPosition &p : m_all)
        if (p.needsUpload()) out << p.id;
    out.sort();
    return out;
}

void AudioPendingStore::noteServerValue(const QString &id, double sec)
{
    if (id.isEmpty()) return;
    m_seen.insert(id, sec);
    auto it = m_all.find(id);
    if (it == m_all.end()) return;
    if (!it->baseKnown) { it->baseSec = sec; it->baseKnown = true; save(); return; }
    if (!it->dirty && !close1(it->baseSec, sec)) { it->baseSec = sec; it->positionSec = sec; save(); }   // clean entry follows the server
}

void AudioPendingStore::record(const QString &id, double positionSec, double durationSec, qint64 nowMs, double listenedDelta,
                               const QString &title, const QString &author)
{
    if (id.isEmpty()) return;
    AudioPosition &p = entry(id);
    p.positionSec = std::max(0.0, positionSec);
    if (durationSec > 0) p.durationSec = durationSec;
    p.savedAt = nowMs;
    p.touchedAt = nowMs;
    p.dirty = true;
    if (!title.isEmpty()) p.title = title;
    if (!author.isEmpty()) p.author = author;
    if (listenedDelta > 0) {
        if (p.sessionId.isEmpty()) {
            p.sessionId = QStringLiteral("oriel-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
            p.startedAt = nowMs;
        }
        p.listenedSec += listenedDelta;
        p.listenedDirty = true;
    }
    save();
}

void AudioPendingStore::beginSession(const QString &id, double startSec, qint64 nowMs)
{
    if (id.isEmpty()) return;
    AudioPosition &p = entry(id);
    p.touchedAt = nowMs;
    if (!p.listenedDirty) {   // an unsent session keeps accumulating: its time must not be lost
        p.sessionId = QStringLiteral("oriel-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
        p.startedAt = nowMs;
        p.startSec = startSec;
        p.listenedSec = 0;
    }
    save();
}

void AudioPendingStore::markUploaded(const QString &id, double positionSec, double listenedSec)
{
    auto it = m_all.find(id);
    if (it == m_all.end()) return;
    if (it->dirty && std::fabs(it->positionSec - positionSec) < 0.01) {
        it->dirty = false;
        it->baseSec = positionSec;
        it->baseKnown = true;
    }
    if (it->listenedDirty && it->listenedSec <= listenedSec + 0.001) it->listenedDirty = false;
    save();
}

bool AudioPendingStore::knownServerValue(const QString &id, double *sec) const
{
    const auto it = m_all.constFind(id);
    if (it != m_all.constEnd() && it->baseKnown) { *sec = it->baseSec; return true; }
    const auto s = m_seen.constFind(id);
    if (s == m_seen.constEnd()) return false;
    *sec = *s;
    return true;
}

void AudioPendingStore::adopt(const QString &id, double sec, qint64 nowMs, bool persist)
{
    adopt(id, sec, nowMs, nowMs, persist);
}

void AudioPendingStore::adopt(const QString &id, double sec, qint64 recencyMs, qint64 nowMs, bool persist)
{
    AudioPosition &p = entry(id);
    p.positionSec = sec;
    p.baseSec = sec;
    p.baseKnown = true;
    p.dirty = false;
    p.savedAt = recencyMs;
    p.touchedAt = nowMs;
    m_seen.insert(id, sec);
    if (persist) save(); else m_dirtyFile = true;
}

void AudioPendingStore::acknowledge(const QString &id, double sec, qint64 nowMs)
{
    auto it = m_all.find(id);
    if (it == m_all.end()) { noteServerValue(id, sec); return; }
    if (!it->dirty) { adopt(id, sec, nowMs); return; }
    it->baseSec = sec;
    it->baseKnown = true;
    if (std::fabs(it->positionSec - sec) < 0.01) it->dirty = false;   // what we owed is what the server accepted
    it->touchedAt = nowMs;
    m_seen.insert(id, sec);
    save();
}

void AudioPendingStore::setAlternate(const QString &id, double sec, qint64 atMs, bool isLocal, qint64 nowMs)
{
    AudioPosition &p = entry(id);
    p.altSec = sec;
    p.altAt = atMs;
    p.altIsLocal = isLocal;
    p.touchedAt = nowMs;
    save();
}

void AudioPendingStore::drop(const QString &id)
{
    if (m_all.remove(id)) save();
}

AudioResolution AudioPendingStore::resolve(const AudioPosition &local, bool serverFound, double serverSec, qint64 serverLastUpdate, qint64 skewMs)
{
    AudioResolution r;
    r.usedSec = local.positionSec;
    if (!serverFound) return r;                                   // nothing on the server: ours goes up
    if (close1(local.positionSec, serverSec)) { r.action = AudioResolution::Synced; r.usedSec = serverSec; return r; }
    const bool serverMoved = local.baseKnown ? !close1(serverSec, local.baseSec) : serverSec > 1.0;
    const bool localMoved = local.baseKnown ? !close1(local.positionSec, local.baseSec) : true;
    if (!serverMoved) return r;                                   // rule 1: nobody else moved it, whatever lastUpdate says
    if (!localMoved) { r.action = AudioResolution::Adopt; r.usedSec = serverSec; return r; }   // rule 2
    // Rule 3: both moved. The later one wins, compared on the server's clock.
    r.conflict = true;
    const qint64 localAt = local.savedAt + skewMs;
    if (serverLastUpdate > 0) r.localWins = localAt >= serverLastUpdate;
    else r.localWins = local.positionSec >= serverSec;           // no server time: keep the further position
    r.significant = std::fabs(local.positionSec - serverSec) > 60.0;
    if (r.localWins) { r.action = AudioResolution::Upload; r.usedSec = local.positionSec; r.otherSec = serverSec; r.otherAtMs = serverLastUpdate; }
    else { r.action = AudioResolution::Adopt; r.usedSec = serverSec; r.otherSec = local.positionSec; r.otherAtMs = local.savedAt; }
    return r;
}

void AudioPendingStore::load()
{
    QFile f(m_file);
    if (!f.open(QIODevice::ReadOnly)) return;
    const QJsonDocument d = QJsonDocument::fromJson(f.readAll());
    if (!d.isObject() || d.object().value("version").toInt() != kVersion) {
        // Another version (a downgrade): keep the file aside rather than let the next save overwrite it (R3P-21).
        if (d.isObject()) { f.close(); QFile::rename(m_file, m_file + QStringLiteral(".version-%1-%2").arg(d.object().value("version").toInt()).arg(QDateTime::currentSecsSinceEpoch())); }
        return;
    }
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    for (const QJsonValue &v : d.object().value("positions").toArray()) {
        const QJsonObject o = v.toObject();
        AudioPosition p;
        p.id = o.value("id").toString();
        p.positionSec = o.value("pos").toDouble();
        p.durationSec = o.value("dur").toDouble();
        p.savedAt = static_cast<qint64>(o.value("savedAt").toDouble());
        p.touchedAt = o.contains("touchedAt") ? static_cast<qint64>(o.value("touchedAt").toDouble()) : now;   // older files: retention restarts now
        p.baseSec = o.value("base").toDouble();
        p.baseKnown = o.value("baseKnown").toBool();
        p.dirty = o.value("dirty").toBool();
        p.sessionId = o.value("sessionId").toString();
        p.startedAt = static_cast<qint64>(o.value("startedAt").toDouble());
        p.startSec = o.value("startSec").toDouble();
        p.listenedSec = o.value("listened").toDouble();
        p.listenedDirty = o.value("listenedDirty").toBool();
        p.title = o.value("title").toString();
        p.author = o.value("author").toString();
        p.altSec = o.value("altSec").toDouble(-1);
        p.altAt = static_cast<qint64>(o.value("altAt").toDouble());
        p.altIsLocal = o.value("altIsLocal").toBool();
        if (p.altSec >= 0 && now - p.altAt > kAltKeepMs) p.altSec = -1;
        if (p.id.isEmpty() || (!p.needsUpload() && now - p.touchedAt > kKeepSyncedMs)) continue;
        m_all.insert(p.id, p);
    }
}

void AudioPendingStore::save() const
{
    m_dirtyFile = false;
    QJsonArray arr;
    for (const AudioPosition &p : m_all)
        arr.append(QJsonObject{{"id", p.id}, {"pos", p.positionSec}, {"dur", p.durationSec}, {"savedAt", double(p.savedAt)}, {"touchedAt", double(p.touchedAt)},
                               {"base", p.baseSec}, {"baseKnown", p.baseKnown}, {"dirty", p.dirty},
                               {"sessionId", p.sessionId}, {"startedAt", double(p.startedAt)}, {"startSec", p.startSec},
                               {"listened", p.listenedSec}, {"listenedDirty", p.listenedDirty},
                               {"title", p.title}, {"author", p.author},
                               {"altSec", p.altSec}, {"altAt", double(p.altAt)}, {"altIsLocal", p.altIsLocal}});
    QDir().mkpath(QFileInfo(m_file).absolutePath());
    QSaveFile f(m_file);
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(QJsonObject{{"version", kVersion}, {"positions", arr}}).toJson(QJsonDocument::Compact));
    f.commit();
}

} // namespace abp
