// SPDX-License-Identifier: MIT
#include "ebook_pending.h"
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace abp {

static constexpr qint64 kKeepSyncedMs = 90LL * 24 * 3600 * 1000;

EbookPendingStore::EbookPendingStore(const QString &file, QObject *parent) : QObject(parent), m_file(file) { load(); }

void EbookPendingStore::put(const EbookPosition &p)
{
    if (!p.valid()) return;
    EbookPosition e = p;
    e.dirty = true;
    e.touchedAt = QDateTime::currentMSecsSinceEpoch();
    const auto old = m_all.constFind(e.id);
    if (!e.baseKnown && old != m_all.constEnd()) { e.baseCfi = old->baseCfi; e.baseKnown = old->baseKnown; }
    m_all.insert(e.id, e);
    save();
}

void EbookPendingStore::markSynced(const QString &id, const QString &cfi)
{
    auto it = m_all.find(id);
    if (it == m_all.end() || it->cfi != cfi || !it->dirty) return;
    it->dirty = false;
    it->baseCfi = cfi;
    it->baseKnown = true;
    save();
}

void EbookPendingStore::setBaseline(const QString &id, const QString &serverCfi)
{
    auto it = m_all.find(id);
    if (it == m_all.end() || it->baseKnown) return;
    it->baseCfi = serverCfi;
    it->baseKnown = true;
    save();
}

void EbookPendingStore::drop(const QString &id)
{
    if (m_all.remove(id)) save();
}

QStringList EbookPendingStore::dirtyIds() const
{
    QStringList out;
    for (const EbookPosition &p : m_all)
        if (p.dirty) out << p.id;
    out.sort();
    return out;
}

EbookPendingStore::Decision EbookPendingStore::decide(const EbookPosition &local, const QString &serverCfi, qint64 serverLastUpdate, qint64 skewMs)
{
    if (serverCfi == local.cfi) return Decision::AlreadyEqual;
    if (serverCfi.isEmpty()) return Decision::UploadLocal;                       // never opened elsewhere
    if (local.baseKnown && serverCfi == local.baseCfi) return Decision::UploadLocal;   // nobody else moved: lastUpdate is irrelevant
    if (local.baseKnown && local.cfi == local.baseCfi) return Decision::UseServer;     // only the server moved
    return local.savedAt + skewMs >= serverLastUpdate ? Decision::UploadLocal : Decision::UseServer;   // both moved (or unknown): later wins
}

QString EbookPendingStore::startLocation(const EbookPosition &local, const QString &serverCfi, qint64 serverLastUpdate, bool serverKnown, qint64 skewMs)
{
    if (!local.valid()) return serverCfi;
    if (!serverKnown) return local.cfi;                  // offline: what we last saw here
    if (!local.dirty) return serverCfi.isEmpty() ? local.cfi : serverCfi;   // the server has it, and may have moved on
    return decide(local, serverCfi, serverLastUpdate, skewMs) == Decision::UseServer ? serverCfi : local.cfi;
}

void EbookPendingStore::load()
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
        EbookPosition p;
        p.id = o.value("id").toString();
        p.cfi = o.value("cfi").toString();
        p.fraction = o.value("fraction").toDouble();
        p.finished = o.value("finished").toInt(-1);
        p.savedAt = static_cast<qint64>(o.value("savedAt").toDouble());
        p.touchedAt = o.contains("touchedAt") ? static_cast<qint64>(o.value("touchedAt").toDouble()) : now;   // retention counts from the device clock (R3P-3)
        p.dirty = o.value("dirty").toBool(true);
        p.baseCfi = o.value("baseCfi").toString();
        p.baseKnown = o.value("baseKnown").toBool(false);
        if (!p.valid() || (!p.dirty && now - p.touchedAt > kKeepSyncedMs)) continue;
        m_all.insert(p.id, p);
    }
}

void EbookPendingStore::save() const
{
    QJsonArray arr;
    for (const EbookPosition &p : m_all)
        arr.append(QJsonObject{{"id", p.id}, {"cfi", p.cfi}, {"fraction", p.fraction}, {"finished", p.finished},
                               {"savedAt", double(p.savedAt)}, {"touchedAt", double(p.touchedAt)}, {"dirty", p.dirty}, {"baseCfi", p.baseCfi}, {"baseKnown", p.baseKnown}});
    QDir().mkpath(QFileInfo(m_file).absolutePath());
    QSaveFile f(m_file);
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(QJsonObject{{"version", kVersion}, {"positions", arr}}).toJson(QJsonDocument::Compact));
    f.commit();
}

} // namespace abp
