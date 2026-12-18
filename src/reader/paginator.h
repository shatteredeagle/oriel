// SPDX-License-Identifier: MIT
// Splits a laid-out chapter into pages: lines are packed greedily into bands of at most the page height and a line is
// never split between two pages. Records the first document position and the vertical band of every page, which gives
// (position <-> page) in O(log pages).
#pragma once
#include <QSizeF>
#include <QTextDocument>
#include <QVector>

namespace abp {

class Paginator {
public:
    // Lays the document out for pages of this size (the document is modified: page size, no margin).
    void layout(QTextDocument *doc, QSizeF pageSize);
    QSizeF pageSize() const { return m_size; }
    int pageCount() const { return m_starts.size(); }
    // First document position on the page / one past the last (clamped).
    int pageStart(int page) const;
    int pageEnd(int page) const;
    // Page that shows this document position (clamped to the valid range).
    int pageForOffset(int pos) const;
    // The page's band in document coordinates: top is where its first line starts (page 0: the document top), the height
    // ends at its last line's bottom, so a line of the next page is never half visible.
    qreal pageTop(int page) const { return m_tops.value(qBound(0, page, int(m_tops.size()) - 1)); }
    qreal pageContentHeight(int page) const { return qMin(m_size.height(), m_bottoms.value(qBound(0, page, int(m_bottoms.size()) - 1)) - pageTop(page)); }

private:
    QSizeF m_size{0, 0};
    int m_length = 0;
    QVector<int> m_starts;
    QVector<qreal> m_tops, m_bottoms;
};

} // namespace abp
