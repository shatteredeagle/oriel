// SPDX-License-Identifier: MIT
// Local bookmarks and highlights for ebooks. Audiobookshelf has no ebook bookmark API, so they live in one JSON file in
// the app data directory, keyed by library item id:
//   { "version": 1, "books": { "<itemId>": { "bookmarks": [...], "highlights": [...] } } }
// Positions are EPUB CFIs (src/reader/cfi.h), never page numbers, so they survive font, theme and window changes. A plain
// text offset ("off", independent of layout) rides along as a fallback and as the sort key.
#pragma once
#include <QHash>
#include <QString>
#include <QVector>

namespace abp {

struct Bookmark {
    QString id;
    QString cfi;        // epubcfi(...) of the first text on the page when it was made
    int spine = 0;
    int off = 0;        // plain-text offset in the chapter (layout independent)
    QString chapter;    // chapter title at creation, for the list
    QString snippet;
    qint64 created = 0; // ms since epoch
};

struct Highlight {
    QString id;
    QString cfi;        // start
    QString endCfi;     // the last selected character (inclusive)
    int spine = 0;
    int off = 0, end = 0;   // [off, end) plain-text offsets, fallback for the CFIs
    QString chapter;
    QString text;
    QString note;
    qint64 created = 0;
};

class AnnotationStore {
public:
    explicit AnnotationStore(const QString &path = {});
    // Empty path: <AppData>/reader/annotations.json
    static QString defaultPath();
    QString path() const { return m_path; }

    QVector<Bookmark> bookmarks(const QString &book) const { return m_books.value(book).bookmarks; }
    QVector<Highlight> highlights(const QString &book) const { return m_books.value(book).highlights; }
    QString addBookmark(const QString &book, Bookmark b);        // returns the new id
    bool removeBookmark(const QString &book, const QString &id);
    QString addHighlight(const QString &book, Highlight h);
    bool removeHighlight(const QString &book, const QString &id);
    bool setNote(const QString &book, const QString &id, const QString &note);

    bool load();
    bool save() const;
    static QString newId();

private:
    struct Book { QVector<Bookmark> bookmarks; QVector<Highlight> highlights; };
    QString m_path;
    QHash<QString, Book> m_books;
};

} // namespace abp
