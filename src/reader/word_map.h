// SPDX-License-Identifier: MIT
// BookBridge word map: where, in the EPUB, the narrator is at each moment of the audiobook.
//
// Format (verified against a real 12.7 h book, 107 237 points; see docs/ebook-reader.md):
//   { abs_id, map_version, duration, status:"ready", chapters:[{href, spine_index, spine_step}], points:[[sec, ch, path]...] }
//   * `chapters` lists the spine documents the map covers. Field 2 of a point is an index INTO THAT ARRAY (not the spine
//     index); `href` is the zip entry name of the document, so EpubBook::spineIndexForPath(href) gives the spine item.
//   * `path` is "/4/2/4/1:17": a step list from <html>, where an even step 2n selects the n-th ELEMENT child and an odd
//     step 2k+1 selects the text between element k and element k+1 (k = 0: the text before the first element); ":17"
//     is a character offset into that text node's raw text. A point marks the START of a word/phrase.
//   * points are sorted by time, and in document order within a chapter.
#pragma once
#include <QByteArray>
#include <QString>
#include <QVector>

namespace abp {

class WordMap {
public:
    // Parses the JSON body. On failure returns an invalid map and fills *error.
    static WordMap parse(const QByteArray &json, QString *error = nullptr);

    bool isValid() const { return m_valid; }
    QString absId() const { return m_absId; }
    QString version() const { return m_version; }
    double duration() const { return m_duration; }
    QString epubSha256() const { return m_epubSha; }   // hash of the EPUB the map was built from (may be empty)
    int pointCount() const { return m_secs.size(); }
    int chapterCount() const { return m_hrefs.size(); }
    QString chapterHref(int c) const { return m_hrefs.value(c); }
    double timeAt(int i) const { return m_secs[i]; }
    int chapterAt(int i) const { return m_chapter[i]; }
    const QString &pathAt(int i) const { return m_paths[i]; }

    // Index of the last point with time <= sec; -1 when sec is before the first point (or the map is empty).
    int pointForSeconds(double sec) const;
    // True when no point lies within `margin` seconds before sec although a later point exists: the audio is not 1:1
    // with the text here (narration the book does not contain). False before the first point and after the last.
    bool inGap(double sec, double margin) const;
    // Half-open point range [first, last) of a map chapter (empty when it has no points).
    void chapterRange(int chapter, int *first, int *last) const;
    // Map chapter that contains the audio position; before the first point it is the first chapter, after the last the last.
    int chapterForSeconds(double sec) const;

private:
    bool m_valid = false;
    QString m_absId, m_version, m_epubSha;
    double m_duration = 0;
    QVector<QString> m_hrefs;
    QVector<double> m_secs;
    QVector<int> m_chapter;
    QVector<QString> m_paths;
};

} // namespace abp
