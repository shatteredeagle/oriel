// SPDX-License-Identifier: MIT
#include "book_merge.h"
#include "group_model.h"
#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>

namespace abp {

namespace {
QString fold(const QString &s)
{
    const QString d = s.normalized(QString::NormalizationForm_D).toLower();
    QString out;
    bool space = true;
    for (const QChar c : d) {
        if (c.category() == QChar::Mark_NonSpacing)
            continue;                                   // accents
        if (c.isLetterOrNumber()) {
            out += c;
            space = false;
        } else if (c == QLatin1Char('\'') || c == QChar(0x2019)) {
            continue;                                   // "don't" == "dont"
        } else if (!space) {
            out += QLatin1Char(' ');
            space = true;
        }
    }
    return out.trimmed();
}
QString dropArticle(const QString &t)
{
    for (const QString &a : {QStringLiteral("the "), QStringLiteral("a "), QStringLiteral("an ")})
        if (t.startsWith(a) && t.size() > a.size())
            return t.mid(a.size());
    return t;
}
QString stripEditionNotes(QString t)
{
    static const QRegularExpression re(QStringLiteral("[\\(\\[]\\s*(un)?abridged[^\\)\\]]*[\\)\\]]"),
                                       QRegularExpression::CaseInsensitiveOption);
    return t.remove(re);
}
} // namespace

QString normalizeTitle(const QString &title) { return dropArticle(fold(stripEditionNotes(title))); }

QString normalizeMainTitle(const QString &title)
{
    QString t = stripEditionNotes(title);
    int cut = t.indexOf(QLatin1Char(':'));
    const int dash = t.indexOf(QStringLiteral(" - "));
    if (dash >= 0 && (cut < 0 || dash < cut))
        cut = dash;
    return dropArticle(fold(cut > 0 ? t.left(cut) : t));
}

QString primaryAuthorKey(const QString &author)
{
    static const QRegularExpression sep(QStringLiteral("\\s*(?:,|;|&|\\band\\b)\\s*"), QRegularExpression::CaseInsensitiveOption);
    const QStringList parts = author.split(sep, Qt::SkipEmptyParts);
    return parts.isEmpty() ? QString() : fold(parts.first());
}

QVector<BookSummary> mergeEditions(const QVector<BookSummary> &items)
{
    auto isEbookOnly = [](const BookSummary &b) { return !b.hasAudio && !b.ebookFormat.isEmpty(); };
    auto wantsCompanion = [](const BookSummary &b) { return b.hasAudio && b.ebookFormat.isEmpty(); };

    // candidate lists in a fixed order (bookId), so the pairing never depends on the order of the input
    QVector<int> ebooks, audios;
    for (int i = 0; i < items.size(); ++i) {
        if (isEbookOnly(items.at(i))) ebooks.push_back(i);
        else if (wantsCompanion(items.at(i))) audios.push_back(i);
    }
    auto byId = [&](int a, int b) { return items.at(a).bookId < items.at(b).bookId; };
    std::sort(ebooks.begin(), ebooks.end(), byId);
    std::sort(audios.begin(), audios.end(), byId);

    QHash<int, int> pairOf;                  // audio index -> ebook index
    QSet<int> usedEbooks;
    for (int pass = 0; pass < 3; ++pass) {
        auto key = [&](const BookSummary &b) {
            const QString a = primaryAuthorKey(b.author);
            if (pass == 2) {
                // titles differ more than a subtitle: same author, same series and the same volume number is still one book
                const QStringList names = seriesNames(b.series);
                if (a.isEmpty() || names.isEmpty())
                    return QString();
                const double seq = seriesSequence(b.series, names.first());
                if (seq <= 0)
                    return QString();
                return QStringLiteral("series\x1f") + fold(names.first()) + QLatin1Char('\x1f') + QString::number(seq) + QLatin1Char('\x1f') + a;
            }
            const QString t = pass == 0 ? normalizeTitle(b.title) : normalizeMainTitle(b.title);
            return (a.isEmpty() || t.isEmpty()) ? QString() : t + QLatin1Char('\x1f') + a;
        };
        QHash<QString, QVector<int>> audioByKey;
        for (int a : audios)
            if (!pairOf.contains(a))
                if (const QString k = key(items.at(a)); !k.isEmpty())
                    audioByKey[k].push_back(a);
        for (int e : ebooks) {
            if (usedEbooks.contains(e))
                continue;
            const QString k = key(items.at(e));
            auto it = audioByKey.find(k);
            if (k.isEmpty() || it == audioByKey.end() || it->isEmpty())
                continue;
            const int a = it->takeFirst();    // smallest bookId among the editions
            pairOf.insert(a, e);
            usedEbooks.insert(e);
        }
    }

    QVector<BookSummary> out;
    out.reserve(items.size());
    for (int i = 0; i < items.size(); ++i) {
        if (usedEbooks.contains(i))
            continue;
        BookSummary b = items.at(i);
        if (const auto it = pairOf.constFind(i); it != pairOf.constEnd()) {
            const BookSummary &e = items.at(it.value());
            b.ebookItemId = e.bookId;
            b.ebookFormat = e.ebookFormat;
            b.ebookProgress = e.ebookProgress;
            b.ebookLocation = e.ebookLocation;
            b.lastUpdate = std::max(b.lastUpdate, e.lastUpdate);
            if (b.series.isEmpty()) b.series = e.series;
        } else if (!b.ebookFormat.isEmpty()) {
            b.ebookItemId = b.bookId;
        }
        out.push_back(b);
    }
    return out;
}

} // namespace abp
