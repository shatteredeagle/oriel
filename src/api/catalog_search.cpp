// SPDX-License-Identifier: MIT
#include "catalog_search.h"
#include <algorithm>
#include <QChar>
#include <QStringList>

namespace abp {

QString foldText(const QString &s)
{
    const QString d = s.normalized(QString::NormalizationForm_D);
    QString out;
    out.reserve(d.size());
    bool space = false;
    for (const QChar c : d) {
        const auto cat = c.category();
        if (cat == QChar::Mark_NonSpacing || cat == QChar::Mark_SpacingCombining || cat == QChar::Mark_Enclosing)
            continue;
        if (c.isLetterOrNumber()) {
            out += c.toCaseFolded();
            space = false;
        } else if (!space && !out.isEmpty()) {
            out += QLatin1Char(' ');
            space = true;
        }
    }
    if (out.endsWith(QLatin1Char(' ')))
        out.chop(1);
    return out;
}

namespace {

bool hasWordPrefix(const QStringList &fieldWords, const QStringList &queryWords)
{
    // every query word is the start of some word of the field
    for (const QString &q : queryWords) {
        bool found = false;
        for (const QString &w : fieldWords)
            if (w.startsWith(q)) { found = true; break; }
        if (!found) return false;
    }
    return true;
}

bool allContained(const QString &field, const QStringList &queryWords)
{
    for (const QString &q : queryWords)
        if (!field.contains(q)) return false;
    return true;
}

} // namespace

QVector<SearchHit> searchBooks(const QVector<BookSummary> &books, const QString &query, int limit)
{
    bool wantEbook = false, wantAudio = false;
    QStringList plain;
    for (const QString &w : query.split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
        if (w.startsWith(QLatin1String("format:"), Qt::CaseInsensitive)) {
            const QString f = w.mid(7).toLower();
            if (f == QLatin1String("ebook") || f == QLatin1String("ebooks")) wantEbook = true;
            else if (f == QLatin1String("audio")) wantAudio = true;
            continue;                       // an unknown or empty format token is ignored, as in the library box
        }
        plain << w;
    }
    const QString q = foldText(plain.join(QLatin1Char(' ')));
    const QStringList qw = q.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (qw.isEmpty() && !wantEbook && !wantAudio)
        return {};

    QVector<SearchHit> hits;
    for (int i = 0; i < books.size(); ++i) {
        const BookSummary &b = books.at(i);
        if (wantEbook && b.ebookFormat.isEmpty()) continue;
        if (wantAudio && !b.hasAudio) continue;
        SearchHit h;
        h.bookId = b.bookId;
        h.index = i;
        if (qw.isEmpty()) {
            h.score = 1;
        } else {
            const QString title = foldText(b.title), author = foldText(b.author), series = foldText(b.series),
                          narrator = foldText(b.narrator);
            const QStringList tw = title.split(QLatin1Char(' '), Qt::SkipEmptyParts);
            if (title == q) { h.score = 1000; h.field = SearchHit::Title; }
            else if (title.startsWith(q)) { h.score = 800; h.field = SearchHit::Title; }
            else if (hasWordPrefix(tw, qw)) { h.score = 600; h.field = SearchHit::Title; }
            else if (title.contains(q)) { h.score = 500; h.field = SearchHit::Title; }
            else if (allContained(author, qw)) { h.score = 400; h.field = SearchHit::Author; }
            else if (allContained(series, qw)) { h.score = 300; h.field = SearchHit::Series; }
            else if (allContained(narrator, qw)) { h.score = 200; h.field = SearchHit::Narrator; }
            else if (allContained(title + QLatin1Char(' ') + author + QLatin1Char(' ') + series + QLatin1Char(' ') + narrator, qw)) {
                h.score = 100; h.field = SearchHit::Mixed;
            } else continue;
        }
        hits.push_back(h);
    }
    std::stable_sort(hits.begin(), hits.end(), [&](const SearchHit &a, const SearchHit &b) {
        if (a.score != b.score) return a.score > b.score;
        const BookSummary &x = books.at(a.index), &y = books.at(b.index);
        if (x.isFinished != y.isFinished) return !x.isFinished;
        const bool xp = x.progress > 0, yp = y.progress > 0;
        if (xp != yp) return xp;
        const QString tx = foldText(x.title), ty = foldText(y.title);
        if (tx != ty) return tx < ty;
        return x.bookId < y.bookId;
    });
    if (limit > 0 && hits.size() > limit)
        hits.resize(limit);
    return hits;
}

} // namespace abp
