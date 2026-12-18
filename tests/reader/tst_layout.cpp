// SPDX-License-Identifier: MIT
// Pagination and sentence splitting.
#include "chapter_document.h"
#include "paginator.h"
#include "sentence_index.h"
#include <QFile>
#include <QAbstractTextDocumentLayout>
#include <QTextBlock>
#include <QTextLayout>
#include <QtTest>

using namespace abp;

static QByteArray fixture(const char *n)
{
    QFile f(QStringLiteral(ABP_FIXTURES_DIR "/") + QString::fromLatin1(n));
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

static QStringList split(const QString &t)
{
    SentenceIndex s = SentenceIndex::build(t);
    QStringList out;
    for (int i = 0; i < s.count(); ++i) out << t.mid(s.at(i).start, s.at(i).end - s.at(i).start);
    return out;
}

class TstLayout : public QObject {
    Q_OBJECT
private slots:
    void pagesCoverTheChapter();
    void biggerFontMorePages();
    void offsetToPageRoundTrips();
    void noLineStraddlesAPage();
    void emptyDocument();
    void sentencesBasic();
    void sentencesAbbreviationsAndInitials();
    void sentencesDialogue();
    void sentencesEllipsisAndBlocks();
    void sentenceLookup();
};

static std::unique_ptr<EpubBook> book() { return EpubBook::open(fixture("tiny.epub")); }

void TstLayout::pagesCoverTheChapter()
{
    auto b = book();
    RenderOptions o;
    o.font = QFont(QStringLiteral("Sans"), 14);
    o.viewport = QSizeF(260, 120);
    auto d = ChapterDocument::build(*b, 1, o);
    Paginator pg;
    pg.layout(d->document(), QSizeF(260, 120));
    QVERIFY2(pg.pageCount() > 2, qPrintable(QString::number(pg.pageCount())));
    QCOMPARE(pg.pageStart(0), 0);
    for (int p = 1; p < pg.pageCount(); ++p) QVERIFY(pg.pageStart(p) >= pg.pageStart(p - 1));
    QVERIFY(pg.pageStart(1) > 0);
    QCOMPARE(pg.pageEnd(pg.pageCount() - 1), d->plainText().size());
    QCOMPARE(pg.pageEnd(0), pg.pageStart(1));
}

void TstLayout::biggerFontMorePages()
{
    auto b = book();
    int last = 0;
    for (int pt : {10, 14, 22}) {
        RenderOptions o;
        o.font = QFont(QStringLiteral("Sans"), pt);
        o.viewport = QSizeF(300, 200);
        auto d = ChapterDocument::build(*b, 1, o);
        Paginator pg;
        pg.layout(d->document(), QSizeF(300, 200));
        QVERIFY(pg.pageCount() > last);
        last = pg.pageCount();
    }
}

void TstLayout::offsetToPageRoundTrips()
{
    auto b = book();
    RenderOptions o;
    o.font = QFont(QStringLiteral("Sans"), 14);
    o.viewport = QSizeF(260, 120);
    auto d = ChapterDocument::build(*b, 1, o);
    Paginator pg;
    pg.layout(d->document(), QSizeF(260, 120));
    int prev = 0;
    for (int pos = 0; pos < d->plainText().size(); ++pos) {
        const int p = pg.pageForOffset(pos);
        QVERIFY(p >= prev);                       // monotonic
        QVERIFY(pos >= pg.pageStart(p) && pos < pg.pageEnd(p) + 1);
        prev = p;
    }
    QCOMPARE(pg.pageForOffset(-5), 0);
    QCOMPARE(pg.pageForOffset(1 << 20), pg.pageCount() - 1);
    // the first character of a page belongs to that page
    for (int p = 0; p < pg.pageCount(); ++p) QCOMPARE(pg.pageForOffset(pg.pageStart(p)), p);
    // a mid-text anchor (Alder) lands on the page whose range contains it
    const int alder = d->docOffset(QStringLiteral("/4/4/1:4"));
    const int ap = pg.pageForOffset(alder);
    QVERIFY(pg.pageStart(ap) <= alder && alder < pg.pageEnd(ap));
}

void TstLayout::noLineStraddlesAPage()
{
    auto b = book();
    for (int pt : {10, 13, 17}) {
        RenderOptions o;
        o.font = QFont(QStringLiteral("Sans"), pt);
        o.viewport = QSizeF(240, 131);
        auto d = ChapterDocument::build(*b, 1, o);
        Paginator pg;
        pg.layout(d->document(), QSizeF(240, 131));
        QTextDocument *doc = d->document();
        int checked = 0;
        for (QTextBlock blk = doc->begin(); blk.isValid(); blk = blk.next()) {
            const qreal top = doc->documentLayout()->blockBoundingRect(blk).top();
            for (int i = 0; i < blk.layout()->lineCount(); ++i) {
                const QTextLine l = blk.layout()->lineAt(i);
                const int page = pg.pageForOffset(blk.position() + l.textStart());
                const qreal y = top + l.y(), bottom = y + l.height();
                QVERIFY2(y >= pg.pageTop(page) - 0.01, "a line starts inside its page band");
                QVERIFY2(bottom <= pg.pageTop(page) + 131.0 + 0.6, qPrintable(QStringLiteral("pt %1: line %2..%3 runs past page %4 (top %5)").arg(pt).arg(y).arg(bottom).arg(page).arg(pg.pageTop(page))));
                QVERIFY(bottom <= pg.pageTop(page) + pg.pageContentHeight(page) + 0.01);
                ++checked;
            }
        }
        QVERIFY(checked > 10);
    }
}

void TstLayout::emptyDocument()
{
    QTextDocument doc;
    Paginator pg;
    pg.layout(&doc, QSizeF(300, 300));
    QCOMPARE(pg.pageCount(), 1);
    QCOMPARE(pg.pageForOffset(0), 0);
}

void TstLayout::sentencesBasic()
{
    QCOMPARE(split(QStringLiteral("It was late. The rain fell! Who knew? Nobody.")),
             (QStringList{"It was late.", "The rain fell!", "Who knew?", "Nobody."}));
    QCOMPARE(split(QStringLiteral("  ")), QStringList());
    QCOMPARE(split(QStringLiteral("no terminator here")), (QStringList{"no terminator here"}));
    QCOMPARE(split(QStringLiteral("Pi is 3.14 and that is that. Right.")), (QStringList{"Pi is 3.14 and that is that.", "Right."}));
}

void TstLayout::sentencesAbbreviationsAndInitials()
{
    QCOMPARE(split(QStringLiteral("Mr. Alder met Dr. Wren on St. Mary’s Road. They talked.")),
             (QStringList{"Mr. Alder met Dr. Wren on St. Mary’s Road.", "They talked."}));
    QCOMPARE(split(QStringLiteral("J. R. Pell laughed. It was short.")), (QStringList{"J. R. Pell laughed.", "It was short."}));
    QCOMPARE(split(QStringLiteral("He left at 9 a.m. sharp. Then silence.")), (QStringList{"He left at 9 a.m. sharp.", "Then silence."}));
    QCOMPARE(split(QStringLiteral("I did it, i.e. I tried. Nothing.")), (QStringList{"I did it, i.e. I tried.", "Nothing."}));
    // "No." is a complete sentence in dialogue, not an abbreviation
    QCOMPARE(split(QStringLiteral("\"No.\" She left.")), (QStringList{"\"No.\"", "She left."}));
}

void TstLayout::sentencesDialogue()
{
    // a tag after the quote continues the sentence
    QCOMPARE(split(QStringLiteral("“Why?” she asked. “Because it is raining,” he said. “Is that all?” “That is all.”")),
             (QStringList{"“Why?” she asked.", "“Because it is raining,” he said.", "“Is that all?”", "“That is all.”"}));
    QCOMPARE(split(QStringLiteral("\"Hello.\" He nodded. \"Hello,\" said Dr. Wren. \"You are late.\"")),
             (QStringList{"\"Hello.\"", "He nodded.", "\"Hello,\" said Dr. Wren.", "\"You are late.\""}));
    QCOMPARE(split(QStringLiteral("He said, \"I walked. It took hours!\" The clock struck nine.")),
             (QStringList{"He said, \"I walked.", "It took hours!\"", "The clock struck nine."}));
    QCOMPARE(split(QStringLiteral("‘Stop!’ he shouted. ‘Now.’")), (QStringList{"‘Stop!’ he shouted.", "‘Now.’"}));
}

void TstLayout::sentencesEllipsisAndBlocks()
{
    QCOMPARE(split(QStringLiteral("Well... maybe. I think so… and then he left. Done.")),
             (QStringList{"Well... maybe.", "I think so… and then he left.", "Done."}));
    QCOMPARE(split(QStringLiteral("She waited...\nThen she went.")), (QStringList{"She waited...", "Then she went."}));
    QCOMPARE(split(QStringLiteral("Chapter One\nIt began. It ended")), (QStringList{"Chapter One", "It began.", "It ended"}));   // a heading is its own sentence
    QCOMPARE(split(QStringLiteral("What?! Yes.")), (QStringList{"What?!", "Yes."}));
}

void TstLayout::sentenceLookup()
{
    const QString t = QStringLiteral("One two. Three four.\nFive.");
    SentenceIndex s = SentenceIndex::build(t);
    QCOMPARE(s.count(), 3);
    QCOMPARE(s.indexAt(0), 0);
    QCOMPARE(s.indexAt(7), 0);
    QCOMPARE(s.indexAt(8), 0);    // the space belongs to the sentence before it
    QCOMPARE(s.indexAt(9), 1);
    QCOMPARE(s.indexAt(20), 1);   // the newline
    QCOMPARE(s.indexAt(21), 2);
    QCOMPARE(s.indexAt(999), 2);
    QCOMPARE(s.indexAt(-3), 0);
    QCOMPARE(SentenceIndex::build(QString()).indexAt(0), -1);
}

QTEST_MAIN(TstLayout)
#include "tst_layout.moc"
