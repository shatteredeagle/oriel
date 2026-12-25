// SPDX-License-Identifier: MIT
// An opened EPUB: container.xml -> OPF (metadata, manifest, spine) -> table of contents (EPUB 3 nav or NCX).
// All paths are zip entry names (the form the BookBridge word map uses in `chapters[].href`).
#pragma once
#include "zip_reader.h"
#include <QString>
#include <QVector>
#include <memory>

namespace abp {

struct SpineItem {
    QString id;
    QString path;        // zip entry name
    QString mediaType;
    bool linear = true;
};

struct TocEntry {
    QString title;
    QString path;        // zip entry name, without fragment
    QString fragment;
    int level = 0;
    int spineIndex = -1; // -1 when the target is not in the spine
};

class EpubBook {
public:
    // Returns null and sets *error when the data is not a usable EPUB.
    static std::unique_ptr<EpubBook> open(const QByteArray &data, QString *error = nullptr);

    QString title() const { return m_title; }
    QString author() const { return m_author; }
    const QVector<SpineItem> &spine() const { return m_spine; }
    // Right-to-left book: <spine page-progression-direction="rtl"> or, when that is absent, dir="rtl" on the first readable
    // document's <html>/<body>. Pages are turned right to left (Left means forward) and a spread has its first page on the right.
    bool rtl() const { return m_rtl; }
    const QVector<TocEntry> &toc() const { return m_toc; }
    // Images and other binaries (up to ZipReader::kMaxEntry).
    QByteArray read(const QString &path) const { return m_zip.read(path); }
    // Text documents and style sheets (up to ZipReader::kMaxTextEntry).
    QByteArray readText(const QString &path) const { return m_zip.read(path, nullptr, ZipReader::kMaxTextEntry); }
    bool contains(const QString &path) const { return m_zip.contains(path); }
    // Uncompressed size of a spine document: a cheap stand-in for its share of the book (reading progress).
    qint64 spineBytes(int spineIndex) const { return spineIndex >= 0 && spineIndex < m_spine.size() ? m_zip.uncompressedSize(m_spine[spineIndex].path) : 0; }
    int spineIndexForPath(const QString &path) const;
    // Where a reader with no saved place starts: the book's own "start reading" mark (<guide> reference type text/bodymatter,
    // or an EPUB 3 landmark bodymatter), so cover, title and copyright pages are skipped. -1 when the book names none.
    int startSpine() const { return m_startSpine; }
    // Title of the TOC entry that points at this spine item, or "" .
    QString chapterTitle(int spineIndex) const;
    // Joins a link written in `fromPath`'s document with the document's folder; resolves "..", %xx, drops #fragment.
    static QString resolvePath(const QString &fromPath, const QString &href, QString *fragment = nullptr);

private:
    explicit EpubBook(QByteArray data) : m_zip(std::move(data)) {}
    QByteArray readOpen(const QString &path);
    qint64 m_openBudget = 48LL * 1024 * 1024;
    void parseToc(const QString &navPath, const QString &ncxPath);
    ZipReader m_zip;
    QString m_title, m_author;
    bool m_rtl = false;
    int m_startSpine = -1;
    QVector<SpineItem> m_spine;
    QVector<TocEntry> m_toc;
};

} // namespace abp
