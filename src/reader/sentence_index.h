// SPDX-License-Identifier: MIT
// Sentence boundaries of a chapter's plain text, precomputed once so that "which sentence is this offset in" is a
// binary search. The splitter is a heuristic made for narrative prose with dialogue; it knows common abbreviations
// (Mr., Dr., St., ...), initials (J. R. Pell), ellipses and dialogue tags ("Why?" she asked.).
#pragma once
#include <QString>
#include <QVector>

namespace abp {

struct TextRange {
    int start = 0, end = 0;   // [start, end), end excludes trailing whitespace
    bool valid() const { return end > start; }
};

class SentenceIndex {
public:
    static SentenceIndex build(const QString &text);
    int count() const { return m_ranges.size(); }
    TextRange at(int i) const { return i >= 0 && i < m_ranges.size() ? m_ranges[i] : TextRange(); }
    // Index of the sentence containing offset; offsets in the whitespace between sentences belong to the previous one.
    // -1 when the text has no sentence.
    int indexAt(int offset) const;
    TextRange rangeAt(int offset) const { return at(indexAt(offset)); }

private:
    QVector<TextRange> m_ranges;
};

} // namespace abp
