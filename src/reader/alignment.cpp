// SPDX-License-Identifier: MIT
#include "alignment.h"
#include <algorithm>

namespace abp {

AlignmentTable AlignmentTable::build(const WordMap &map, int mapChapter, const ChapterDocument &doc, int *dropped)
{
    AlignmentTable t;
    int first, last;
    map.chapterRange(mapChapter, &first, &last);
    int running = 0, drop = 0;
    QVector<int> steps;
    t.m_secs.reserve(last - first);
    t.m_offs.reserve(last - first);
    for (int i = first; i < last; ++i) {
        int raw;
        int off = -1;
        if (ChapterDocument::parseCfi(map.pathAt(i), &steps, &raw)) off = doc.docOffset(steps, raw);
        if (off < 0) { ++drop; continue; }
        running = qMax(running, off);    // keep it non-decreasing: a stray point must not send the page backwards
        t.m_secs << map.timeAt(i);
        t.m_offs << running;
    }
    if (dropped) *dropped = drop;
    return t;
}

int AlignmentTable::offsetAt(double sec) const
{
    if (m_secs.isEmpty()) return 0;
    auto it = std::upper_bound(m_secs.begin(), m_secs.end(), sec);
    return it == m_secs.begin() ? m_offs.first() : m_offs[int(it - m_secs.begin()) - 1];
}

double AlignmentTable::secondsAt(int offset) const
{
    if (m_secs.isEmpty()) return 0;
    auto it = std::upper_bound(m_offs.begin(), m_offs.end(), offset);
    return it == m_offs.begin() ? m_secs.first() : m_secs[int(it - m_offs.begin()) - 1];
}

Alignment::Alignment(std::shared_ptr<const WordMap> map, const EpubBook *book, DocumentSource source)
    : m_map(std::move(map)), m_book(book), m_source(std::move(source))
{
    if (!isValid() || !m_book) return;
    for (int c = 0; c < m_map->chapterCount(); ++c) m_spine << m_book->spineIndexForPath(m_map->chapterHref(c));
}

int Alignment::mapChapterOfSpine(int spineIndex) const
{
    for (int c = 0; c < m_spine.size(); ++c)
        if (m_spine[c] == spineIndex) {
            int a, b;
            m_map->chapterRange(c, &a, &b);
            if (b > a) return c;
        }
    return -1;
}

const AlignmentTable *Alignment::table(int mapChapter)
{
    auto it = m_tables.constFind(mapChapter);
    if (it != m_tables.constEnd()) return it->get();
    auto t = std::make_shared<AlignmentTable>();
    const int spine = spineIndexOf(mapChapter);
    if (spine >= 0)
        if (const ChapterDocument *doc = m_source(spine)) {
            int dropped = 0;
            *t = AlignmentTable::build(*m_map, mapChapter, *doc, &dropped);
            m_dropped += dropped;
        }
    m_tables.insert(mapChapter, t);
    return t.get();
}

TextPosition Alignment::locate(double sec)
{
    TextPosition p;
    if (!isValid()) return p;
    const int pt = m_map->pointForSeconds(sec);
    p.mapChapter = m_map->chapterForSeconds(sec);
    p.spineIndex = spineIndexOf(p.mapChapter);
    if (p.spineIndex < 0) return p;
    const AlignmentTable *t = table(p.mapChapter);
    if (!t || t->isEmpty()) return p;
    p.offset = t->offsetAt(sec);
    p.point = pt;
    const bool pastEnd = pt == m_map->pointCount() - 1 && sec > t->lastSeconds() + 5;   // credits after the last word
    p.kind = pt < 0 ? TextPosition::BeforeStart : pastEnd ? TextPosition::AfterEnd : TextPosition::Exact;
    return p;
}

double Alignment::secondsFor(int spineIndex, int offset)
{
    const int c = mapChapterOfSpine(spineIndex);
    if (c < 0) return -1;
    const AlignmentTable *t = table(c);
    return t && !t->isEmpty() ? t->secondsAt(offset) : -1;
}

double Alignment::chapterStartSeconds(int spineIndex)
{
    const int c = mapChapterOfSpine(spineIndex);
    if (c < 0) return -1;
    const AlignmentTable *t = table(c);
    return t && !t->isEmpty() ? t->firstSeconds() : -1;
}

} // namespace abp
