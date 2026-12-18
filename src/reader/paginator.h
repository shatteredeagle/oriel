// SPDX-License-Identifier: MIT
// Splits a laid-out chapter into pages. QTextDocument's own page layout keeps a text line from straddling a page
// boundary, so a page is the band [n * pageHeight, (n + 1) * pageHeight) of the document; this class records the
// first document position of every page, which gives (position <-> page) in O(log pages).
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
    // Top of the page in document coordinates.
    qreal pageTop(int page) const { return page * m_size.height(); }

private:
    QSizeF m_size{0, 0};
    int m_length = 0;
    QVector<int> m_starts;
};

} // namespace abp
