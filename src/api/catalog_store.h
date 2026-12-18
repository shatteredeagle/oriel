// SPDX-License-Identifier: MIT
// The merged library on disk (JSON), so the app and the headless core can show and serve a browse tree before the
// network answers. Holds titles, authors, series, progress, ids and formats, and the cover as a server-relative
// path. Never a token: the cover url is rebuilt from the client when the file is loaded.
#pragma once
#include "abs_parse.h"
#include "types.h"
#include <QString>
#include <QVector>
#include <optional>

namespace abp {

struct CatalogState {
    QVector<LibraryInfo> libraries;     // the selector list as shown (including the "all" entry)
    QString currentLibraryId;
    QVector<BookSummary> books;         // merged entries of the current library (or of all)
    qint64 savedAt = 0;                 // ms since epoch
};

constexpr int kCatalogFileVersion = 1;

QByteArray catalogToJson(const CatalogState &s);
// nullopt for anything that is not a catalog file of this version (corrupt, truncated, newer, wrong shape).
std::optional<CatalogState> catalogFromJson(const QByteArray &json);
// Atomic: written next to the file and renamed over it, so a crash leaves the old file or the new one.
bool saveCatalogFile(const QString &path, const CatalogState &s);
std::optional<CatalogState> loadCatalogFile(const QString &path);

} // namespace abp
