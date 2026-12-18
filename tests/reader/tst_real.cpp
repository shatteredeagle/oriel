// SPDX-License-Identifier: MIT
// Checks a real book against its real word map. Skipped unless both files are given (the book is never in the repo):
//   ABP_EPUB_FILE=/path/book.epub ABP_WORDMAP_FILE=/path/wordmap.json ctest -R reader_real -V
#include "alignment.h"
#include "paginator.h"
#include "sentence_index.h"
#include <QElapsedTimer>
#include <QAbstractTextDocumentLayout>
#include <QFile>
#include <QPainter>
#include <QtTest>
#include <map>

using namespace abp;

class TstReal : public QObject {
    Q_OBJECT
private slots:
    void realBook();
};

static QByteArray slurp(const QByteArray &envName)
{
    QFile f(QString::fromLocal8Bit(qgetenv(envName.constData())));
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

void TstReal::realBook()
{
    if (qEnvironmentVariableIsEmpty("ABP_EPUB_FILE") || qEnvironmentVariableIsEmpty("ABP_WORDMAP_FILE"))
        QSKIP("set ABP_EPUB_FILE and ABP_WORDMAP_FILE to run");
    QString err;
    auto book = EpubBook::open(slurp("ABP_EPUB_FILE"), &err);
    QVERIFY2(book, qPrintable(err));
    auto map = std::make_shared<WordMap>(WordMap::parse(slurp("ABP_WORDMAP_FILE"), &err));
    QVERIFY2(map->isValid(), qPrintable(err));
    qInfo() << "book" << book->title() << "spine" << book->spine().size() << "toc" << book->toc().size() << "points" << map->pointCount();

    RenderOptions ro;
    ro.font = QFont(QStringLiteral("Sans"), 12);
    ro.viewport = QSizeF(600, 800);
    std::map<int, std::unique_ptr<ChapterDocument>> docs;
    auto source = [&](int spine) -> const ChapterDocument * {
        auto &d = docs[spine];
        if (!d) d = ChapterDocument::build(*book, spine, ro);
        return d.get();
    };
    // 1) every point resolves to a document offset, in document order, on a non-space character
    int unresolved = 0, backwards = 0, onSpace = 0, total = 0;
    for (int c = 0; c < map->chapterCount(); ++c) {
        const int spine = book->spineIndexForPath(map->chapterHref(c));
        QVERIFY2(spine >= 0, qPrintable(map->chapterHref(c)));
        const ChapterDocument *doc = source(spine);
        int a, b, prev = -1;
        map->chapterRange(c, &a, &b);
        QVector<int> steps;
        int raw;
        for (int i = a; i < b; ++i, ++total) {
            if (!ChapterDocument::parseCfi(map->pathAt(i), &steps, &raw)) { ++unresolved; continue; }
            const int off = doc->docOffset(steps, raw);
            if (off < 0) { ++unresolved; continue; }
            if (off < prev) ++backwards;
            prev = off;
            if (off < doc->plainText().size() && doc->plainText()[off].isSpace()) ++onSpace;
        }
    }
    qInfo() << "points" << total << "unresolved" << unresolved << "backwards" << backwards << "on whitespace" << onSpace;
    QCOMPARE(unresolved, 0);
    QCOMPARE(backwards, 0);
    QVERIFY(onSpace < total / 200);

    // 2) walk the audio in 250 ms steps like the player tick: the sentence must never go back inside a chapter, and
    //    must not flicker (a sentence, once left, is not re-entered)
    Alignment al(map, book.get(), source);
    std::map<int, SentenceIndex> sentences;
    int prevChapter = -1, prevSentence = -1, backSteps = 0, changes = 0, ticks = 0;
    QElapsedTimer timer;
    timer.start();
    for (double t = 0; t < map->duration(); t += 0.25, ++ticks) {
        TextPosition p = al.locate(t);
        QVERIFY(p.valid());
        auto it = sentences.find(p.spineIndex);
        if (it == sentences.end()) it = sentences.emplace(p.spineIndex, SentenceIndex::build(source(p.spineIndex)->plainText())).first;
        const int s = it->second.indexAt(p.offset);
        if (p.mapChapter == prevChapter) {
            if (s < prevSentence) ++backSteps;
            if (s != prevSentence) ++changes;
        } else {
            ++changes;
        }
        prevChapter = p.mapChapter;
        prevSentence = s;
    }
    qInfo() << "ticks" << ticks << "sentence changes" << changes << "backwards" << backSteps << "in" << timer.elapsed() << "ms (includes loading every chapter)";
    QCOMPARE(backSteps, 0);

    // 3) timing cost of one tick once everything is loaded
    timer.restart();
    for (int i = 0; i < 100000; ++i) {
        TextPosition p = al.locate((i * 0.4567) - int(i * 0.4567 / map->duration()) * map->duration());
        sentences[p.spineIndex].indexAt(p.offset);
    }
    qInfo() << "100000 locate+sentence lookups:" << timer.elapsed() << "ms";

    // 4) what is "spoken" at some timestamps (eyeball these against the audio text)
    for (double frac : {0.02, 0.1, 0.33, 0.5, 0.77, 0.95}) {
        const double t = map->duration() * frac;
        TextPosition p = al.locate(t);
        const QString &text = docs[p.spineIndex]->plainText();
        TextRange r = sentences[p.spineIndex].rangeAt(p.offset);
        qInfo().noquote() << QStringLiteral("t=%1s chapter %2 (%3) offset %4: [%5]").arg(t, 0, 'f', 1).arg(p.mapChapter)
            .arg(book->chapterTitle(p.spineIndex)).arg(p.offset).arg(text.mid(r.start, qMin(220, r.end - r.start)));
    }

    // 5) pagination of a real chapter at a phone-ish and a desktop page size
    const int spine = book->spineIndexForPath(map->chapterHref(5));
    for (QSizeF page : {QSizeF(360, 560), QSizeF(700, 900)}) {
        ChapterDocument *d = const_cast<ChapterDocument *>(source(spine));
        Paginator pg;
        timer.restart();
        pg.layout(d->document(), page);
        qInfo() << "chapter" << spine << "page" << page << "->" << pg.pageCount() << "pages," << d->plainText().size() << "chars, layout" << timer.elapsed() << "ms";
        QVERIFY(pg.pageCount() > 3);
    }
    // optional: write the first pages of two chapters as PNGs (ABP_PAGE_SHOT=/dir) to look at the layout of a real book
    const QString shotDir = qEnvironmentVariable("ABP_PAGE_SHOT");
    if (!shotDir.isEmpty()) {
        for (int c : {0, 5}) {
            ro.viewport = QSizeF(520, 640);
            auto d = ChapterDocument::build(*book, book->spineIndexForPath(map->chapterHref(c)), ro);
            Paginator pg;
            pg.layout(d->document(), QSizeF(520, 640));
            for (int page = 0; page < 2; ++page) {
                QImage img(520, 640, QImage::Format_ARGB32_Premultiplied);
                img.fill(QColor("#fdfdfc"));
                QPainter p(&img);
                p.translate(0, -pg.pageTop(page));
                QAbstractTextDocumentLayout::PaintContext ctx;
                ctx.clip = QRectF(0, pg.pageTop(page), 520, pg.pageContentHeight(page));
                p.setClipRect(ctx.clip);
                ctx.palette.setColor(QPalette::Text, QColor("#1c1c1c"));
                d->document()->documentLayout()->draw(&p, ctx);
                p.end();
                img.save(QStringLiteral("%1/book-c%2-p%3.png").arg(shotDir).arg(c).arg(page));
            }
        }
    }
}

QTEST_MAIN(TstReal)
#include "tst_real.moc"
