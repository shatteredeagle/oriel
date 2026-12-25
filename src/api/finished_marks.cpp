// SPDX-License-Identifier: MIT
#include "finished_marks.h"
#include <QDir>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace abp {

QStringList FinishedMark::targets() const
{
    QStringList t;
    if (!audioId.isEmpty()) t << audioId;
    if (!ebookId.isEmpty() && ebookId != audioId) t << ebookId;
    return t;
}

FinishedMarks::FinishedMarks(const QString &file, QObject *parent) : QObject(parent), m_file(file) { load(); }

void FinishedMarks::put(const FinishedMark &m)
{
    if (!m.valid()) return;
    FinishedMark e = m;
    e.dirty = true;
    e.owed = e.targets();
    e.deliveredAt = 0;
    m_all.insert(e.id, e);
    save();
}

QStringList FinishedMarks::dirtyIds() const
{
    QStringList out;
    for (const FinishedMark &m : m_all)
        if (m.dirty) out << m.id;
    out.sort();
    return out;
}

void FinishedMarks::delivered(const QString &id, const QString &targetItem, qint64 nowMs)
{
    auto it = m_all.find(id);
    if (it == m_all.end()) return;
    it->owed.removeAll(targetItem);
    it->deliveredAt = nowMs;
    it->dirty = !it->owed.isEmpty();
    save();
}

void FinishedMarks::drop(const QString &id)
{
    if (m_all.remove(id)) save();
}

FinishedMark FinishedMarks::guarding(const QString &itemId, qint64 nowMs) const
{
    for (const FinishedMark &m : m_all) {
        if (m.audioId != itemId && m.ebookId != itemId && m.id != itemId) continue;
        if (m.dirty || (m.deliveredAt > 0 && nowMs - m.deliveredAt < kGraceMs)) return m;
    }
    return {};
}

QList<FinishedMark> FinishedMarks::guardingAll(qint64 nowMs) const
{
    QList<FinishedMark> out;
    for (const FinishedMark &m : m_all)
        if (m.dirty || (m.deliveredAt > 0 && nowMs - m.deliveredAt < kGraceMs)) out << m;
    return out;
}

void FinishedMarks::load()
{
    QFile f(m_file);
    if (!f.open(QIODevice::ReadOnly)) return;
    const QJsonDocument d = QJsonDocument::fromJson(f.readAll());
    if (!d.isObject() || d.object().value("version").toInt() != kVersion) {
        // Another version (a downgrade): keep the file aside rather than let the next save overwrite it (R3P-21).
        if (d.isObject()) { f.close(); QFile::rename(m_file, m_file + QStringLiteral(".version-%1-%2").arg(d.object().value("version").toInt()).arg(QDateTime::currentSecsSinceEpoch())); }
        return;
    }
    for (const QJsonValue &v : d.object().value("marks").toArray()) {
        const QJsonObject o = v.toObject();
        FinishedMark m;
        m.id = o.value("id").toString();
        m.finished = o.value("finished").toBool();
        m.audioId = o.value("audioId").toString();
        m.ebookId = o.value("ebookId").toString();
        m.positionSec = o.value("positionSec").toDouble(-1);
        m.durationSec = o.value("durationSec").toDouble();
        m.ebookFraction = o.value("ebookFraction").toDouble(-1);
        m.setAt = static_cast<qint64>(o.value("setAt").toDouble());
        for (const QJsonValue &t : o.value("owed").toArray()) m.owed << t.toString();
        m.dirty = !m.owed.isEmpty();
        if (!m.valid() || !m.dirty) continue;   // a delivered mark only matters as a grace period within one run
        m_all.insert(m.id, m);
    }
}

void FinishedMarks::save() const
{
    QJsonArray arr;
    for (const FinishedMark &m : m_all) {
        if (!m.dirty) continue;
        arr.append(QJsonObject{{"id", m.id}, {"finished", m.finished}, {"audioId", m.audioId}, {"ebookId", m.ebookId},
                               {"positionSec", m.positionSec}, {"durationSec", m.durationSec}, {"ebookFraction", m.ebookFraction},
                               {"setAt", double(m.setAt)}, {"owed", QJsonArray::fromStringList(m.owed)}});
    }
    QDir().mkpath(QFileInfo(m_file).absolutePath());
    QSaveFile f(m_file);
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(QJsonObject{{"version", kVersion}, {"marks", arr}}).toJson(QJsonDocument::Compact));
    f.commit();
}

} // namespace abp
