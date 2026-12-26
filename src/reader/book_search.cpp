// SPDX-License-Identifier: MIT
#include "book_search.h"
#include <QElapsedTimer>

namespace abp {

BookSearch::BookSearch(QObject *parent) : QObject(parent)
{
    m_timer.setSingleShot(true);
    m_timer.setInterval(0);
    connect(&m_timer, &QTimer::timeout, this, &BookSearch::step);
}

void BookSearch::start(const QVector<int> &spines, TextFn text, const QString &query, int maxHits, int sliceMs, ReadyFn ready)
{
    cancel();
    m_hits.clear();
    m_truncated = false;
    m_query = query.simplified();
    m_spines = spines;
    m_text = std::move(text);
    m_ready = std::move(ready);
    m_next = 0;
    m_max = qMax(1, maxHits);
    m_slice = qMax(1, sliceMs);
    if (m_query.size() < 2 || !m_text) {
        m_spines.clear();
        emit hitsChanged();
        emit finished();
        return;
    }
    m_running = true;
    m_timer.start();
}

void BookSearch::cancel()
{
    m_timer.stop();
    m_running = false;
    m_waiting = false;
}

void BookSearch::resume()
{
    if (!m_running || !m_waiting) return;
    m_waiting = false;
    m_timer.start();
}

void BookSearch::step()
{
    if (!m_running) return;
    QElapsedTimer t;
    t.start();
    bool found = false;
    bool waiting = false;
    while (m_next < m_spines.size() && !m_truncated) {
        if (m_ready && !m_ready(m_spines[m_next])) { waiting = true; break; }
        const int spine = m_spines[m_next++];
        const QVector<Hit> hs = scan(spine, m_text(spine), m_query, m_max - m_hits.size());
        if (!hs.isEmpty()) { m_hits += hs; found = true; }
        if (m_hits.size() >= m_max) m_truncated = true;
        if (t.elapsed() >= m_slice) break;
    }
    if (found) emit hitsChanged();
    if (waiting) { m_waiting = true; return; }     // resume() restarts it when the chapter is ready
    if (m_next >= m_spines.size() || m_truncated) {
        m_running = false;
        if (!found) emit hitsChanged();
        emit finished();
        return;
    }
    m_timer.start();
}

static QString collapse(const QString &s)
{
    QString r = s.simplified();
    if (!s.isEmpty() && s.front().isSpace() && !r.isEmpty()) r.prepend(QLatin1Char(' '));
    if (!s.isEmpty() && s.back().isSpace() && !r.isEmpty()) r.append(QLatin1Char(' '));
    return r;
}

QVector<BookSearch::Hit> BookSearch::scan(int spine, const QString &text, const QString &query, int limit)
{
    QVector<Hit> out;
    const QString q = query.simplified();
    if (q.isEmpty() || text.isEmpty() || limit <= 0) return out;
    // Block breaks and line breaks count as spaces so a phrase can run across them; the length stays the same.
    QString flat = text;
    for (QChar &c : flat)
        if (c == QLatin1Char('\n') || c == QChar(QChar::LineSeparator) || c == QChar(QChar::ParagraphSeparator) || c == QChar(0xFFFC) || c == QLatin1Char('\t')) c = QLatin1Char(' ');
    int from = 0;
    while (out.size() < limit) {
        const int i = flat.indexOf(q, from, Qt::CaseInsensitive);
        if (i < 0) break;
        Hit h;
        h.spine = spine;
        h.offset = i;
        h.length = q.size();
        int b = qMax(0, i - 40);
        if (b > 0) { while (b < i && !flat[b - 1].isSpace()) ++b; }     // start on a word
        int e = qMin(flat.size(), i + q.size() + 70);
        if (e < flat.size()) { while (e > i + q.size() && !flat[e].isSpace()) --e; }
        h.before = collapse(flat.mid(b, i - b));
        h.hit = flat.mid(i, q.size());
        h.after = collapse(flat.mid(i + q.size(), e - i - q.size()));
        if (b > 0) h.before.prepend(QChar(0x2026));
        if (e < flat.size()) h.after.append(QChar(0x2026));
        out << h;
        from = i + q.size();
    }
    return out;
}

} // namespace abp
