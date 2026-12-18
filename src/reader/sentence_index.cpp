// SPDX-License-Identifier: MIT
#include "sentence_index.h"
#include <QSet>
#include <algorithm>

namespace abp {
namespace {

bool isTerminator(QChar c) { return c == QLatin1Char('.') || c == QLatin1Char('!') || c == QLatin1Char('?') || c == QChar(0x2026); }
bool isCloser(QChar c)
{
    return c == QLatin1Char('"') || c == QLatin1Char('\'') || c == QChar(0x201D) || c == QChar(0x2019) || c == QLatin1Char(')') ||
           c == QLatin1Char(']') || c == QChar(0x00BB) || c == QLatin1Char('*') || c == QChar(0x203A);
}
bool isOpener(QChar c)
{
    return c == QLatin1Char('"') || c == QLatin1Char('\'') || c == QChar(0x201C) || c == QChar(0x2018) || c == QLatin1Char('(') ||
           c == QLatin1Char('[') || c == QChar(0x00AB) || c == QChar(0x2014) || c == QChar(0x2013) || c == QLatin1Char('*') || c == QChar(0x2039);
}
bool isBreak(QChar c) { return c == QLatin1Char('\n') || c == QChar(0x2028) || c == QChar(0x2029); }

const QSet<QString> &abbreviations()
{
    static const QSet<QString> a = {
        QStringLiteral("mr"), QStringLiteral("mrs"), QStringLiteral("ms"), QStringLiteral("dr"), QStringLiteral("st"), QStringLiteral("jr"),
        QStringLiteral("sr"), QStringLiteral("prof"), QStringLiteral("mt"), QStringLiteral("vs"), QStringLiteral("capt"), QStringLiteral("col"),
        QStringLiteral("gen"), QStringLiteral("lt"), QStringLiteral("sgt"), QStringLiteral("cpl"), QStringLiteral("pvt"), QStringLiteral("rev"),
        QStringLiteral("hon"), QStringLiteral("gov"), QStringLiteral("sen"), QStringLiteral("fig"), QStringLiteral("cf"),
        QStringLiteral("approx"), QStringLiteral("inc"), QStringLiteral("ltd"), QStringLiteral("co"), QStringLiteral("corp"), QStringLiteral("mme"),
        QStringLiteral("mlle"), QStringLiteral("messrs"), QStringLiteral("ave"), QStringLiteral("blvd"), QStringLiteral("dept"),
        QStringLiteral("e.g"), QStringLiteral("i.e"), QStringLiteral("a.m"), QStringLiteral("p.m"), QStringLiteral("u.s"),
    };
    return a;
}

// The word (letters and inner dots) that ends right before text[dot]
QString wordBefore(const QString &t, int dot)
{
    int i = dot;
    while (i > 0 && (t[i - 1].isLetter() || t[i - 1] == QLatin1Char('.'))) --i;
    return t.mid(i, dot - i).toLower();
}

} // namespace

SentenceIndex SentenceIndex::build(const QString &t)
{
    SentenceIndex idx;
    const int n = t.size();
    int i = 0;
    auto skipSpace = [&](int p) { while (p < n && t[p].isSpace() && !isBreak(t[p])) ++p; return p; };
    while (i < n) {
        while (i < n && (t[i].isSpace() || isBreak(t[i]))) ++i;   // leading whitespace and blank lines
        if (i >= n) break;
        const int start = i;
        int end = -1;        // exclusive end of the sentence
        int p = i;
        while (p < n) {
            if (isBreak(t[p])) { end = p; break; }
            if (!isTerminator(t[p])) { ++p; continue; }
            const int termStart = p;
            bool onlyDots = true;
            while (p < n && isTerminator(t[p])) { onlyDots = onlyDots && (t[p] == QLatin1Char('.') || t[p] == QChar(0x2026)); ++p; }
            while (p < n && isCloser(t[p])) ++p;
            // A boundary needs whitespace, a line break or the end of the text right after the closers.
            if (p < n && !t[p].isSpace()) continue;
            if (p >= n || isBreak(t[p]) ) { end = p; break; }
            int q = skipSpace(p);
            if (q >= n || isBreak(t[q])) { end = p; break; }
            int r = q;
            while (r < n && isOpener(t[r])) ++r;
            if (r >= n) { end = p; break; }
            const QChar next = t[r];
            if (next.isLower()) continue;                               // "Why?" she asked.  /  wait... what
            if (onlyDots && t[termStart] == QLatin1Char('.') && p == termStart + 1) {
                // a single full stop: abbreviation or initial?
                const QString w = wordBefore(t, termStart);
                if (abbreviations().contains(w)) continue;
                if (w.size() == 1 && t[termStart - 1].isUpper() && (termStart < 2 || !t[termStart - 2].isLetter())) continue;   // J. R. Pell
                if (w.size() == 1 && !w.isEmpty() && w[0].isLetter() && termStart >= 2 && t[termStart - 2] == QLatin1Char('.')) continue;
            }
            end = p;
            break;
        }
        if (end < 0) end = n;
        int e = end;
        while (e > start && t[e - 1].isSpace()) --e;
        if (e > start) idx.m_ranges.push_back({start, e});
        i = end;
    }
    return idx;
}

int SentenceIndex::indexAt(int offset) const
{
    if (m_ranges.isEmpty()) return -1;
    auto it = std::upper_bound(m_ranges.begin(), m_ranges.end(), offset, [](int o, const TextRange &r) { return o < r.start; });
    return it == m_ranges.begin() ? 0 : int(it - m_ranges.begin()) - 1;
}

} // namespace abp
