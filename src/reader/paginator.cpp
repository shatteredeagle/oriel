// SPDX-License-Identifier: MIT
#include "paginator.h"
#include <QAbstractTextDocumentLayout>
#include <QTextBlock>
#include <QTextLayout>
#include <algorithm>
#include <cmath>

namespace abp {

void Paginator::layout(QTextDocument *doc, QSizeF size)
{
    m_size = QSizeF(qMax(40.0, size.width()), qMax(40.0, size.height()));
    doc->setPageSize(m_size);
    doc->setTextWidth(m_size.width());
    m_length = qMax(0, doc->characterCount() - 1);
    m_starts.clear();
    QAbstractTextDocumentLayout *lay = doc->documentLayout();
    int lastPage = -1;
    for (QTextBlock b = doc->begin(); b.isValid(); b = b.next()) {
        const QTextLayout *tl = b.layout();
        if (!tl) continue;
        const qreal top = lay->blockBoundingRect(b).top();
        for (int i = 0; i < tl->lineCount(); ++i) {
            const QTextLine line = tl->lineAt(i);
            // the line's middle decides, so a rounding sliver at a page edge cannot flip it
            const int page = qMax(0, int(std::floor((top + line.y() + line.height() / 2) / m_size.height())));
            const int pos = b.position() + line.textStart();
            while (lastPage < page) { m_starts.push_back(pos); ++lastPage; }   // pages with no line start where the next text does
        }
    }
    if (m_starts.isEmpty()) m_starts.push_back(0);
}

int Paginator::pageStart(int page) const
{
    return m_starts.isEmpty() ? 0 : m_starts[qBound(0, page, int(m_starts.size()) - 1)];
}

int Paginator::pageEnd(int page) const
{
    return page + 1 < m_starts.size() ? m_starts[page + 1] : m_length;
}

int Paginator::pageForOffset(int pos) const
{
    auto it = std::upper_bound(m_starts.begin(), m_starts.end(), pos);
    return qMax(0, int(it - m_starts.begin()) - 1);
}

} // namespace abp
