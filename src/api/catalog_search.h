// SPDX-License-Identifier: MIT
// Ranked search over the merged catalog, for voice ("play X") and the Auto search button. Pure functions: no network,
// no model. Matching is case- and diacritic-insensitive ("Pratchett" finds "Prätchett"); "format:ebook|audio" tokens
// narrow the result as they do in the library search box.
#pragma once
#include "types.h"
#include <QString>
#include <QVector>

namespace abp {

// Lower case, diacritics removed, runs of non-letters/digits collapsed to one space, trimmed.
QString foldText(const QString &s);

struct SearchHit {
    enum Field { Title, Author, Series, Narrator, Mixed };
    QString bookId;
    int score = 0;          // higher is better; see rankings in catalog_search.cpp
    Field field = Title;    // what matched
    int index = -1;         // index into the searched vector
};

// Ranking, best first: exact title (1000), title prefix (800), every word at the start of a title word (600),
// title contains the query (500), author (400), series (300), narrator (200), words spread over several fields (100).
// Ties: unfinished before finished, in-progress first, then title order, then id. Empty query: no hits
// (a query with only format: tokens lists every entry of that format at score 1). `limit` <= 0: no cap.
QVector<SearchHit> searchBooks(const QVector<BookSummary> &books, const QString &query, int limit = 0);

} // namespace abp
