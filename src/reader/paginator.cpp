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
    // One continuous layout, paginated here: QTextDocument's own page breaking lets a line that starts just above the
    // edge run over it (seen with proportional line heights), which would cut a line in half at the bottom of a page.
    doc->setPageSize(QSizeF(m_size.width(), -1));
    doc->setTextWidth(m_size.width());
    m_length = qMax(0, doc->characterCount() - 1);
    m_starts.clear();
    m_tops.clear();
    m_bottoms.clear();
    QAbstractTextDocumentLayout *lay = doc->documentLayout();
    const qreal H = m_size.height();
    qreal curTop = 0, curBottom = 0;
    bool any = false;
    for (QTextBlock b = doc->begin(); b.isValid(); b = b.next()) {
        const QTextLayout *tl = b.layout();
        if (!tl) continue;
        const qreal top = lay->blockBoundingRect(b).top();
        for (int i = 0; i < tl->lineCount(); ++i) {
            const QTextLine line = tl->lineAt(i);
            const qreal y = top + line.y(), bottom = y + line.height();
            const int pos = b.position() + line.textStart();
            if (!any) {
                any = true;
                m_starts.push_back(pos);
                m_tops.push_back(0);
                curTop = 0;
            } else if (bottom > curTop + H + 0.5) {
                m_bottoms.push_back(curBottom);
                m_starts.push_back(pos);
                m_tops.push_back(y);
                curTop = y;
            }
            curBottom = bottom;
        }
    }
    if (!any) { m_starts.push_back(0); m_tops.push_back(0); curBottom = 0; }
    m_bottoms.push_back(curBottom);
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
