// SPDX-License-Identifier: MIT
#include "cross_format.h"
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <cmath>
#include <cstdlib>

namespace abp {

static constexpr qint64 kKeepMs = 180LL * 24 * 3600 * 1000;

QString formatName(Format f) { return f == Format::Audio ? QStringLiteral("audio") : f == Format::Ebook ? QStringLiteral("ebook") : QStringLiteral("none"); }
Format formatFromName(const QString &s) { return s == QLatin1String("audio") ? Format::Audio : s == QLatin1String("ebook") ? Format::Ebook : Format::None; }

QVariantMap CrossResult::toMap() const
{
    return {{QStringLiteral("winner"), formatName(winner)}, {QStringLiteral("convert"), convert},
            {QStringLiteral("margin"), double(marginMs)}, {QStringLiteral("audioSec"), audioSec},
            {QStringLiteral("ebookLocation"), ebookLocation}, {QStringLiteral("reason"), reason}};
}

CrossResult CrossFormatPosition::decide(const CrossEntry &e, bool wordMap)
{
    CrossResult r;
    r.audioSec = e.hasAudio() ? e.audioSeen : 0;
    r.ebookLocation = e.ebookSeen;
    const bool a = e.hasAudio(), b = e.hasEbook();
    if (!a && !b) { r.reason = QStringLiteral("no-progress"); return r; }
    bool winnerFinished = false, otherFinished = false;
    if (a && !b) { r.winner = Format::Audio; winnerFinished = e.audioFinished; r.reason = QStringLiteral("only-audio"); }
    else if (b && !a) { r.winner = Format::Ebook; winnerFinished = e.ebookFinished; r.reason = QStringLiteral("only-ebook"); }
    else {
        r.marginMs = qint64(std::llabs(e.audioMovedAt - e.ebookMovedAt));
        if (r.marginMs < kNearSimultaneousMs) { r.reason = QStringLiteral("near-simultaneous"); return r; }
        const bool audioNewer = e.audioMovedAt > e.ebookMovedAt;
        r.winner = audioNewer ? Format::Audio : Format::Ebook;
        winnerFinished = audioNewer ? e.audioFinished : e.ebookFinished;
        otherFinished = audioNewer ? e.ebookFinished : e.audioFinished;
        r.reason = audioNewer ? QStringLiteral("audio-newer") : QStringLiteral("ebook-newer");
    }
    // A finished flag is a state, not a place: a finished book does not drag the other format to its end.
    if (winnerFinished && !otherFinished) { r.reason = QStringLiteral("winner-finished"); return r; }
    if (!wordMap) { r.reason = QStringLiteral("no-word-map"); return r; }
    const qint64 wonAt = r.winner == Format::Audio ? e.audioMovedAt : e.ebookMovedAt;
    if (e.declined == r.winner && e.declinedAt == wonAt) { r.reason = QStringLiteral("declined"); return r; }
    r.convert = true;
    return r;
}

// ---------------------------------------------------------------- store

CrossFormatStore::CrossFormatStore(const QString &file, QObject *parent) : QObject(parent), m_file(file) { load(); }

bool CrossFormatStore::observeAudio(const QString &id, double sec, qint64 atMs, bool finished)
{
    if (id.isEmpty() || std::isnan(sec)) return false;
    auto it = m_all.find(id);
    if (it == m_all.end()) { CrossEntry n; n.id = id; it = m_all.insert(id, n); }
    CrossEntry &e = *it;
    bool moved = false;
    if (sec > 1.0 && (e.audioSeen < 0 || std::fabs(e.audioSeen - sec) > 1.0)) {   // 0 is "never played", not a move
        e.audioSeen = sec;
        e.audioMovedAt = atMs;
        moved = true;
    }
    if (e.audioFinished != finished) {
        e.audioFinished = finished;
        if (finished && e.audioSeen >= 0) e.audioMovedAt = qMax(e.audioMovedAt, atMs);
        moved = true;
    }
    if (moved) save();
    return moved;
}

bool CrossFormatStore::observeEbook(const QString &id, const QString &cfi, qint64 atMs, bool finished)
{
    if (id.isEmpty() || cfi.isEmpty()) return false;
    auto it = m_all.find(id);
    if (it == m_all.end()) { CrossEntry n; n.id = id; it = m_all.insert(id, n); }
    CrossEntry &e = *it;
    bool moved = false;
    if (e.ebookSeen != cfi) { e.ebookSeen = cfi; e.ebookMovedAt = atMs; moved = true; }
    if (e.ebookFinished != finished) { e.ebookFinished = finished; moved = true; }
    if (moved) save();
    return moved;
}

void CrossFormatStore::decline(const QString &id, Format winner)
{
    auto it = m_all.find(id);
    if (it == m_all.end() || winner == Format::None) return;
    it->declined = winner;
    it->declinedAt = winner == Format::Audio ? it->audioMovedAt : it->ebookMovedAt;
    save();
}

void CrossFormatStore::drop(const QString &id)
{
    if (m_all.remove(id)) save();
}

void CrossFormatStore::load()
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
    for (const QJsonValue &v : d.object().value("books").toArray()) {
        const QJsonObject o = v.toObject();
        CrossEntry e;
        e.id = o.value("id").toString();
        e.audioSeen = o.value("aSeen").toDouble(-1);
        e.audioMovedAt = static_cast<qint64>(o.value("aAt").toDouble());
        e.audioFinished = o.value("aFin").toBool();
        e.ebookSeen = o.value("eSeen").toString();
        e.ebookMovedAt = static_cast<qint64>(o.value("eAt").toDouble());
        e.ebookFinished = o.value("eFin").toBool();
        e.declined = formatFromName(o.value("decl").toString());
        e.declinedAt = static_cast<qint64>(o.value("declAt").toDouble());
        if (e.id.isEmpty() || now - qMax(e.audioMovedAt, e.ebookMovedAt) > kKeepMs) continue;
        m_all.insert(e.id, e);
    }
}

void CrossFormatStore::endBatch()
{
    if (m_batch > 0 && --m_batch == 0 && m_dirty) save();
}

void CrossFormatStore::save() const
{
    if (m_batch > 0) { m_dirty = true; return; }
    m_dirty = false;
    QJsonArray arr;
    for (const CrossEntry &e : m_all)
        arr.append(QJsonObject{{"id", e.id}, {"aSeen", e.audioSeen}, {"aAt", double(e.audioMovedAt)}, {"aFin", e.audioFinished},
                               {"eSeen", e.ebookSeen}, {"eAt", double(e.ebookMovedAt)}, {"eFin", e.ebookFinished},
                               {"decl", formatName(e.declined)}, {"declAt", double(e.declinedAt)}});
    QDir().mkpath(QFileInfo(m_file).absolutePath());
    QSaveFile f(m_file);
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(QJsonObject{{"version", kVersion}, {"books", arr}}).toJson(QJsonDocument::Compact));
    f.commit();
}

} // namespace abp
