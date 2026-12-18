// SPDX-License-Identifier: MIT
#include "word_map.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>

namespace abp {

WordMap WordMap::parse(const QByteArray &json, QString *error)
{
    WordMap m;
    auto fail = [&](const QString &e) { if (error) *error = e; return WordMap(); };
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &pe);
    if (!doc.isObject()) return fail(QStringLiteral("not a word map"));
    const QJsonObject o = doc.object();
    const QString status = o.value(QStringLiteral("status")).toString(QStringLiteral("ready"));
    if (status != QLatin1String("ready")) return fail(QStringLiteral("word map status: %1").arg(status));
    m.m_absId = o.value(QStringLiteral("abs_id")).toString();
    m.m_version = o.value(QStringLiteral("map_version")).toString();
    m.m_duration = o.value(QStringLiteral("duration")).toDouble();
    m.m_epubSha = o.value(QStringLiteral("epub")).toObject().value(QStringLiteral("sha256")).toString().toLower();
    const QJsonArray chs = o.value(QStringLiteral("chapters")).toArray();
    for (const QJsonValue &c : chs) m.m_hrefs << c.toObject().value(QStringLiteral("href")).toString();
    const QJsonArray pts = o.value(QStringLiteral("points")).toArray();
    if (m.m_hrefs.isEmpty() || pts.isEmpty()) return fail(QStringLiteral("word map has no chapters or points"));
    m.m_secs.reserve(pts.size());
    m.m_chapter.reserve(pts.size());
    m.m_paths.reserve(pts.size());
    double last = -1;
    int lastCh = 0;
    for (const QJsonValue &pv : pts) {
        const QJsonArray p = pv.toArray();
        if (p.size() < 3) continue;                                    // skip a malformed point, keep the rest
        const double t = p[0].toDouble(-1);
        const int c = p[1].toInt(-1);
        const QString path = p[2].toString();
        if (t < last || c < lastCh || c >= m.m_hrefs.size() || path.isEmpty()) continue;   // time and chapter must not go backwards
        last = t;
        lastCh = c;
        m.m_secs << t;
        m.m_chapter << c;
        m.m_paths << path;
    }
    if (m.m_secs.isEmpty()) return fail(QStringLiteral("word map has no usable points"));
    m.m_valid = true;
    return m;
}

int WordMap::pointForSeconds(double sec) const
{
    auto it = std::upper_bound(m_secs.begin(), m_secs.end(), sec);
    return int(it - m_secs.begin()) - 1;
}

bool WordMap::inGap(double sec, double margin) const
{
    const int i = pointForSeconds(sec);
    if (i < 0 || i >= m_secs.size() - 1) return false;
    return sec > m_secs[i] + margin;       // the next point is after sec by construction of pointForSeconds
}

void WordMap::chapterRange(int chapter, int *first, int *last) const
{
    auto lo = std::lower_bound(m_chapter.begin(), m_chapter.end(), chapter);
    auto hi = std::upper_bound(m_chapter.begin(), m_chapter.end(), chapter);
    *first = int(lo - m_chapter.begin());
    *last = int(hi - m_chapter.begin());
}

int WordMap::chapterForSeconds(double sec) const
{
    if (m_secs.isEmpty()) return -1;
    const int i = pointForSeconds(sec);
    return m_chapter[i < 0 ? 0 : i];
}

} // namespace abp
