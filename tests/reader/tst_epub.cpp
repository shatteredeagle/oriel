// SPDX-License-Identifier: MIT
#include "chapter_document.h"
#include "epub_book.h"
#include "inflate.h"
#include "zip_reader.h"
#include <QFile>
#include <QtTest>

using namespace abp;

static QByteArray readFile(const QString &name)
{
    QFile f(QStringLiteral(ABP_FIXTURES_DIR "/") + name);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

class TstEpub : public QObject {
    Q_OBJECT
private slots:
    void inflateMatchesZlib();
    void inflateRejectsGarbage();
    void zipReadsEntries();
    void zipRejectsNonZip();
    void opensBook();
    void resolvePaths();
    void tocFromNavWithNcxFallback();
    void documentTextAndOffsets();
    void documentSkipsHeadAndKeepsImage();
};

void TstEpub::inflateMatchesZlib()
{
    // Deflate with a stored, a fixed and a dynamic-Huffman block's worth of varied data, decode with ours.
    QByteArray src;
    for (int i = 0; i < 4000; ++i) src += QByteArray::number(i * 7919 % 1013) + (i % 5 ? " lorem ipsum " : "\n");
    for (int level : {0, 1, 6, 9}) {
        // qCompress = 4-byte length + zlib header (2) + raw deflate + adler32 (4)
        QByteArray z = qCompress(src, level);
        QByteArray comp = z.mid(6, z.size() - 10);
        QByteArray out;
        QVERIFY2(inflateRaw(comp, &out), qPrintable(QStringLiteral("level %1").arg(level)));
        QCOMPARE(out, src);
    }
}

void TstEpub::inflateRejectsGarbage()
{
    QByteArray out;
    QVERIFY(!inflateRaw(QByteArray("\xff\xff\xff\xff\xff", 5), &out));
    QVERIFY(!inflateRaw(QByteArray(), &out));
    // a valid stream cut short
    QByteArray z = qCompress(QByteArray(2000, 'x'), 9);
    const QByteArray good = z.mid(6, z.size() - 10);
    QVERIFY(!inflateRaw(good.left(good.size() / 2), &out));
    // size cap
    QVERIFY(!inflateRaw(good, &out, 100));
}

void TstEpub::zipReadsEntries()
{
    ZipReader z(readFile(QStringLiteral("tiny.epub")));
    QVERIFY2(z.ok(), qPrintable(z.error()));
    QVERIFY(z.contains(QStringLiteral("mimetype")));
    bool ok = false;
    QCOMPARE(z.read(QStringLiteral("mimetype"), &ok), QByteArray("application/epub+zip"));   // stored
    QVERIFY(ok);
    const QByteArray ch1 = z.read(QStringLiteral("OEBPS/text/ch1.xhtml"), &ok);              // deflated
    QVERIFY(ok);
    QVERIFY(ch1.contains("Alder"));
    z.read(QStringLiteral("nope"), &ok);
    QVERIFY(!ok);
}

void TstEpub::zipRejectsNonZip()
{
    QVERIFY(!ZipReader(QByteArray("this is not a zip file at all, not even close")).ok());
    QByteArray cut = readFile(QStringLiteral("tiny.epub")).left(200);
    QVERIFY(!ZipReader(cut).ok());
}

void TstEpub::opensBook()
{
    QString err;
    auto b = EpubBook::open(readFile(QStringLiteral("tiny.epub")), &err);
    QVERIFY2(b, qPrintable(err));
    QCOMPARE(b->title(), QStringLiteral("The Tiny Test Book"));
    QCOMPARE(b->author(), QStringLiteral("A. Fixture"));
    QCOMPARE(b->spine().size(), 3);
    QCOMPARE(b->spine()[1].path, QStringLiteral("OEBPS/text/ch1.xhtml"));
    QVERIFY(!b->spine()[0].linear);
    QCOMPARE(b->spineIndexForPath(QStringLiteral("OEBPS/text/ch2.xhtml")), 2);
    QCOMPARE(b->spineIndexForPath(QStringLiteral("nope.xhtml")), -1);
    QVERIFY(!EpubBook::open(QByteArray("junk"), &err));
    QVERIFY(!err.isEmpty());
}

void TstEpub::resolvePaths()
{
    QString frag;
    QCOMPARE(EpubBook::resolvePath(QStringLiteral("OEBPS/text/ch1.xhtml"), QStringLiteral("../images/dot%20x.png#a"), &frag), QStringLiteral("OEBPS/images/dot x.png"));
    QCOMPARE(frag, QStringLiteral("a"));
    QCOMPARE(EpubBook::resolvePath(QStringLiteral("c.opf"), QStringLiteral("x/./y.html")), QStringLiteral("x/y.html"));
    QCOMPARE(EpubBook::resolvePath(QStringLiteral("a/b.html"), QStringLiteral("/z.html")), QStringLiteral("z.html"));
    QCOMPARE(EpubBook::resolvePath(QStringLiteral("a.html"), QStringLiteral("../../up.html")), QStringLiteral("up.html"));   // cannot escape the zip root
}

void TstEpub::tocFromNavWithNcxFallback()
{
    auto b = EpubBook::open(readFile(QStringLiteral("tiny.epub")));
    QVERIFY(b);
    const auto &toc = b->toc();
    QCOMPARE(toc.size(), 3);   // nav: One, Two, nested "Late in Two"
    QCOMPARE(toc[0].title, QStringLiteral("One"));
    QCOMPARE(toc[0].spineIndex, 1);
    QCOMPARE(toc[2].level, 1);
    QCOMPARE(toc[2].fragment, QStringLiteral("late"));
    QCOMPARE(b->chapterTitle(2), QStringLiteral("Two"));
}

void TstEpub::documentTextAndOffsets()
{
    auto b = EpubBook::open(readFile(QStringLiteral("tiny.epub")));
    QVERIFY(b);
    RenderOptions o;
    o.font = QFont(QStringLiteral("Sans"), 12);
    auto d = ChapterDocument::build(*b, 1, o);
    const QString t = d->plainText();
    QVERIFY(t.startsWith(QStringLiteral("One\nMr. Alder opened the door.")));
    QVERIFY(t.contains(QStringLiteral("lamp flickered twice")));   // &nbsp; became a space-like character
    QVERIFY(!t.contains(QStringLiteral("Tiny")));                 // <head> not rendered
    // "/4/4/1:0" is the first character of the first <p>, "/4/2/1:0" the heading.
    QCOMPARE(d->docOffset(QStringLiteral("/4/2/1:0")), 0);
    const int p1 = d->docOffset(QStringLiteral("/4/4/1:0"));
    QCOMPARE(t.mid(p1, 3), QStringLiteral("Mr."));
    // offset 4 in the raw text is the "A" of Alder
    QCOMPARE(t.mid(d->docOffset(QStringLiteral("/4/4/1:4")), 5), QStringLiteral("Alder"));
    // text after the <em> in the 4th paragraph is text node 3 of that paragraph ("/4/8/3")
    const int after = d->docOffset(QStringLiteral("/4/8/3:0"));
    QVERIFY(after > 0);
    QCOMPARE(t.mid(after, 14), QStringLiteral(" struck nine. "));
    QCOMPARE(t.mid(d->docOffset(QStringLiteral("/4/8/2/1:0")), 5), QStringLiteral("clock"));
    QCOMPARE(d->docOffset(QStringLiteral("/4/99/1:0")), -1);
    QVector<int> s;
    int off;
    QVERIFY(ChapterDocument::parseCfi(QStringLiteral("/4/2/4/1:17"), &s, &off));
    QCOMPARE(s, (QVector<int>{4, 2, 4, 1}));
    QCOMPARE(off, 17);
    QVERIFY(!ChapterDocument::parseCfi(QStringLiteral("4/2"), &s, &off));
    QVERIFY(!ChapterDocument::parseCfi(QStringLiteral("/4/x:1"), &s, &off));
    // fragment anchors
    auto d2 = ChapterDocument::build(*b, 2, o);
    const int late = d2->anchorOffset(QStringLiteral("late"));
    QVERIFY(late > 0);
    QCOMPARE(d2->plainText().mid(late, 3), QStringLiteral("and"));
}

void TstEpub::documentSkipsHeadAndKeepsImage()
{
    auto b = EpubBook::open(readFile(QStringLiteral("tiny.epub")));
    RenderOptions o;
    o.font = QFont(QStringLiteral("Sans"), 12);
    auto d = ChapterDocument::build(*b, 1, o);
    QVERIFY(d->document()->toRawText().contains(QChar::ObjectReplacementCharacter));   // the <img> is in the text flow
    QCOMPARE(d->plainText().size(), d->document()->characterCount() - 1);     // plain-text offsets are document positions
    QTextDocument *doc = d->document();
    QVERIFY(doc->resource(QTextDocument::ImageResource, QUrl(QStringLiteral("epub:///OEBPS/images/dot.png"))).isValid());
}

QTEST_MAIN(TstEpub)
#include "tst_epub.moc"
