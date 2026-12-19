// SPDX-License-Identifier: MIT
// Audio <-> text resolver on top of a WordMap.
//
// For each map chapter we lazily build a table of (seconds, document offset) pairs from the chapter's points, using the
// ChapterDocument's DOM-to-document mapping. Document offsets do not depend on font or page size, so a table stays valid
// when the reader re-lays the chapter out. Lookups are binary searches, cheap enough for every playback tick.
#pragma once
#include "chapter_document.h"
#include "epub_book.h"
#include "word_map.h"
#include <QHash>
#include <functional>
#include <memory>

namespace abp {

// An audio stretch with no map point for longer than this (seconds) is a gap: the reader holds its place there.
constexpr double kGapSeconds = 20.0;
// Conversions between audio time and text (continue between listening and reading) accept the nearest mapped point when it is at most
// this far from the wanted place: 20 s of narration, or 2000 characters of text (about a page and a half, a couple of minutes of speech).
// Further away the position is "in a gap" of the map and nothing is converted.
constexpr double kNearSeconds = kGapSeconds;
constexpr int kNearChars = 2000;

struct TextPosition {
    enum Kind { Exact, BeforeStart, AfterEnd, Unavailable };
    int mapChapter = -1;     // index into the word map's chapters
    int spineIndex = -1;     // spine item of that chapter in the EPUB
    int offset = 0;          // document offset inside the chapter
    int point = -1;          // index of the word map point this position comes from (-1 before the first)
    Kind kind = Unavailable;
    bool valid() const { return kind != Unavailable && spineIndex >= 0; }
};

// One chapter's points: parallel arrays, offsets non-decreasing, seconds non-decreasing.
class AlignmentTable {
public:
    static AlignmentTable build(const WordMap &map, int mapChapter, const ChapterDocument &doc, int *dropped = nullptr);
    bool isEmpty() const { return m_secs.isEmpty(); }
    int size() const { return m_secs.size(); }
    // Offset of the last point at or before sec; the first point's offset before the start.
    int offsetAt(double sec) const;
    // Time of the last point whose offset is <= offset (the first point's time when offset precedes them all).
    double secondsAt(int offset) const;
    // Like offsetAt/secondsAt, but only for a point within `tol` of the wanted place: the last point at or before it, else the first
    // one after it, else nothing (-1). `dist` receives how far the point used is from the wanted place.
    int offsetNear(double sec, double tolSec, double *dist = nullptr) const;
    double secondsNear(int offset, int tolChars, int *dist = nullptr) const;
    double firstSeconds() const { return m_secs.isEmpty() ? 0 : m_secs.first(); }
    double lastSeconds() const { return m_secs.isEmpty() ? 0 : m_secs.last(); }
    int firstOffset() const { return m_offs.isEmpty() ? 0 : m_offs.first(); }
    int lastOffset() const { return m_offs.isEmpty() ? 0 : m_offs.last(); }
    double secondsAtIndex(int i) const { return m_secs[i]; }
    int offsetAtIndex(int i) const { return m_offs[i]; }

private:
    QVector<double> m_secs;
    QVector<int> m_offs;
};

class Alignment {
public:
    // Supplies the laid-out chapter (null when it cannot be built); called at most once per map chapter.
    using DocumentSource = std::function<const ChapterDocument *(int spineIndex)>;
    Alignment(std::shared_ptr<const WordMap> map, const EpubBook *book, DocumentSource source);

    bool isValid() const { return m_map && m_map->isValid(); }
    const WordMap &map() const { return *m_map; }
    int spineIndexOf(int mapChapter) const { return m_spine.value(mapChapter, -1); }
    int mapChapterOfSpine(int spineIndex) const;     // -1 when the map does not cover it

    TextPosition locate(double sec);                 // audio seconds -> text
    // True when sec lies in a gap of the map (no point for more than gapSeconds() after the last one, a later one exists).
    bool inGap(double sec) const { return isValid() && m_map->inGap(sec, m_gapSeconds); }
    double gapSeconds() const { return m_gapSeconds; }
    void setGapSeconds(double s) { m_gapSeconds = s; }
    // Text -> audio seconds; -1 when the chapter is not covered by the map.
    double secondsFor(int spineIndex, int offset);
    // First audio second of a spine chapter (its first point), -1 when not covered.
    double chapterStartSeconds(int spineIndex);
    // Tolerant conversions (see kNearSeconds / kNearChars). Unavailable / -1 when the place is not covered or lies in a gap.
    TextPosition locateNear(double sec, double tolSec = kNearSeconds);
    double secondsForNear(int spineIndex, int offset, int tolChars = kNearChars);
    int droppedPoints() const { return m_dropped; }

private:
    const AlignmentTable *table(int mapChapter);
    std::shared_ptr<const WordMap> m_map;
    const EpubBook *m_book;
    DocumentSource m_source;
    QVector<int> m_spine;
    QHash<int, std::shared_ptr<AlignmentTable>> m_tables;
    int m_dropped = 0;
    double m_gapSeconds = kGapSeconds;
};

} // namespace abp
