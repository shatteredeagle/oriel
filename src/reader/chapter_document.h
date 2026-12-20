// SPDX-License-Identifier: MIT
// One spine item turned into a QTextDocument, plus the bookkeeping that ties DOM positions to it.
//
// The document is built with QTextCursor straight from the parsed XHTML (not through setHtml), so we know
// where every DOM character landed. That is what lets a word-map path ("/4/2/4/1:17": element step 4 = the
// second element child, odd step 2k+1 = the text after the k-th element child, ":17" = character offset in
// that text node's raw text) be turned into a QTextDocument position: docOffset().
// Document positions equal offsets in plainText() (blocks count one character, like '\n').
#pragma once
#include "css.h"
#include "dom.h"
#include "epub_book.h"
#include <QFont>
#include <QHash>
#include <QSet>
#include <QVector>
#include <QSizeF>
#include <QTextDocument>
#include <memory>

namespace abp {

struct RenderOptions {
    QFont font;                       // family and size of body text
    QSizeF viewport{600, 800};        // used to fit images
    double lineHeightPercent = 135;
    bool rtl = false;                 // right-to-left book: paragraphs run and align right to left
};

class ChapterDocument {
public:
    static std::unique_ptr<ChapterDocument> build(const EpubBook &book, int spineIndex, const RenderOptions &opts);

    QTextDocument *document() const { return m_doc.get(); }
    const QString &plainText() const { return m_plain; }
    int spineIndex() const { return m_spine; }

    // Parses "/4/2/4/1:17" into steps {4,2,4,1} and offset 17 (0 when absent). False for a malformed path.
    static bool parseCfi(const QString &cfi, QVector<int> *steps, int *offset);
    // Document position of a DOM text position, or -1 when that text did not make it into the document.
    int docOffset(const QVector<int> &steps, int rawOffset) const;
    int docOffset(const QString &cfi) const;
    // Like docOffset(cfi), but a path that names an element (or a text that did not make it into the document) lands on the
    // nearest text inside it instead of failing. -1 only when nothing under that path was laid out.
    int docOffsetNear(const QString &cfi) const;
    // The DOM path ("/4/2/4/1:17") of the text at this document position (clamped into the nearest text node). Empty when
    // the document has no mapped text.
    QString pathAt(int docPos) const;
    // Position of the element with this id attribute, or -1.
    int anchorOffset(const QString &id) const { return m_anchors.value(id, -1); }

    // Hyperlinks (<a href>): the document range they cover and the href exactly as written (relative to this file).
    struct Link { int start = 0, end = 0; QString href; bool noteref = false; int serial = 0; };
    const QVector<Link> &links() const { return m_links; }
    // Index into links() of the link covering this document position, or -1.
    int linkAt(int pos) const;
    // True when the block containing pos is a heading (h1..h6).
    bool isHeadingAt(int pos) const;

private:
    friend class ChapterBuilder;
    std::unique_ptr<QTextDocument> m_doc;
    QString m_plain;
    int m_spine = -1;
    QHash<QString, QVector<int>> m_textMaps;   // "4/2/4/1" -> doc position per raw character (size len+1)
    QHash<QString, int> m_anchors;
    QVector<Link> m_links;
    QSet<int> m_headingBlocks;   // QTextBlock::position() of heading blocks
};

} // namespace abp
