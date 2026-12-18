// SPDX-License-Identifier: MIT
// One library entry per title: an audiobook and the ebook-only item that is the same title (ABS keeps them as two
// items, usually in two libraries) are folded into the audio item, which gains the ebook's id, format and progress.
#pragma once
#include "types.h"
#include <QString>
#include <QVector>

namespace abp {

// Lowercase, accents and punctuation dropped, leading article and "(Unabridged)" removed, spaces collapsed.
QString normalizeTitle(const QString &title);
// Same, but without the subtitle: everything from the first ':' (or " - ") on is cut first.
QString normalizeMainTitle(const QString &title);
// Normalized first author of an author field ("A, B" / "A & B" / "A and B"); empty when there is none.
QString primaryAuthorKey(const QString &author);

// Pairs each ebook-only item with at most one audio item of the same title and primary author (exact normalized
// title first, then the title without its subtitle). The result does not depend on the order of `items`: ties go to
// the smallest bookId. Audio items that carry an ebook themselves, and unmatched items, are returned unchanged
// (items with an ebook get ebookItemId = their own id). The order of the survivors follows `items`.
QVector<BookSummary> mergeEditions(const QVector<BookSummary> &items);

} // namespace abp
