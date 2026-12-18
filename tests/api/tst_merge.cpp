// SPDX-License-Identifier: MIT
#include "book_merge.h"
#include <QtTest>
#include <algorithm>
#include <random>

using namespace abp;

namespace {
BookSummary audio(const QString &id, const QString &title, const QString &author)
{
    BookSummary b;
    b.bookId = id; b.title = title; b.author = author; b.hasAudio = true; b.durationSec = 3600;
    return b;
}
BookSummary ebook(const QString &id, const QString &title, const QString &author, double prog = 0)
{
    BookSummary b;
    b.bookId = id; b.title = title; b.author = author; b.hasAudio = false; b.ebookFormat = "epub";
    b.ebookProgress = prog; b.progress = prog;
    return b;
}
const BookSummary *find(const QVector<BookSummary> &v, const QString &id)
{
    for (const BookSummary &b : v) if (b.bookId == id) return &b;
    return nullptr;
}
}

class TstMerge : public QObject {
    Q_OBJECT
private slots:
    void normalizing()
    {
        QCOMPARE(normalizeTitle("The Hobbit"), QString("hobbit"));
        QCOMPARE(normalizeTitle("Don’t Panic!"), normalizeTitle("dont panic"));
        QCOMPARE(normalizeTitle("Dune (Unabridged)"), QString("dune"));
        QCOMPARE(normalizeTitle("Café  Society"), QString("cafe society"));
        QCOMPARE(normalizeMainTitle("Sapiens: A Brief History of Humankind"), QString("sapiens"));
        QCOMPARE(primaryAuthorKey("Ann Leckie, Someone Else"), QString("ann leckie"));
        QCOMPARE(primaryAuthorKey("J. R. R. Tolkien & X"), QString("j r r tolkien"));
        QVERIFY(primaryAuthorKey("").isEmpty());
    }
    void pairsAudioWithEbookOnly()
    {
        auto out = mergeEditions({audio("a1", "Ancillary Justice", "Ann Leckie"), ebook("e1", "Ancillary Justice", "Ann Leckie", 0.12)});
        QCOMPARE(out.size(), 1);
        QCOMPARE(out[0].bookId, QString("a1"));
        QCOMPARE(out[0].ebookItemId, QString("e1"));
        QCOMPARE(out[0].ebookFormat, QString("epub"));
        QCOMPARE(out[0].ebookProgress, 0.12);
        QVERIFY(out[0].hasAudio);
    }
    void sameTitleOtherAuthorDoesNotMerge()
    {
        auto out = mergeEditions({audio("a1", "Foundation", "Isaac Asimov"), ebook("e1", "Foundation", "Someone Else")});
        QCOMPARE(out.size(), 2);
        QVERIFY(find(out, "a1")->ebookItemId.isEmpty());
        QCOMPARE(find(out, "e1")->ebookItemId, QString("e1"));
    }
    void missingAuthorNeverMerges()
    {
        QCOMPARE(mergeEditions({audio("a1", "Untitled", ""), ebook("e1", "Untitled", "")}).size(), 2);
    }
    void subtitleOnlyWhenExactFails()
    {
        auto out = mergeEditions({audio("a1", "Sapiens", "Yuval Noah Harari"),
                                  ebook("e1", "Sapiens: A Brief History of Humankind", "Yuval Noah Harari")});
        QCOMPARE(out.size(), 1);
        // an exact match wins over a subtitle match
        out = mergeEditions({audio("a1", "Dune", "Frank Herbert"), audio("a2", "Dune: Deluxe", "Frank Herbert"),
                             ebook("e1", "Dune: Deluxe", "Frank Herbert")});
        QCOMPARE(find(out, "a2")->ebookItemId, QString("e1"));
        QVERIFY(find(out, "a1")->ebookItemId.isEmpty());
    }
    void audioWithOwnEbookKeepsItAndPointsAtItself()
    {
        BookSummary both = audio("a1", "Both", "Au Thor");
        both.ebookFormat = "epub";
        auto out = mergeEditions({both, ebook("e1", "Both", "Au Thor")});
        QCOMPARE(out.size(), 2);
        QCOMPARE(find(out, "a1")->ebookItemId, QString("a1"));
    }
    void multipleEditionsPickOneAndAreOrderIndependent()
    {
        QVector<BookSummary> in = {audio("a2", "Emma", "Jane Austen"), audio("a1", "Emma", "Jane Austen"),
                                   ebook("e2", "Emma", "Jane Austen"), ebook("e1", "Emma", "Jane Austen"),
                                   audio("z", "Other", "Someone")};
        QString want;
        std::mt19937 rng(7);
        for (int i = 0; i < 20; ++i) {
            std::shuffle(in.begin(), in.end(), rng);
            auto out = mergeEditions(in);
            QCOMPARE(out.size(), 3);               // two pairs, one other
            QCOMPARE(find(out, "a1")->ebookItemId, QString("e1"));
            QCOMPARE(find(out, "a2")->ebookItemId, QString("e2"));
            QVERIFY(!find(out, "e1") && !find(out, "e2"));
        }
        // more ebooks than audio: the smallest ids pair, the spare stays as its own row
        auto out = mergeEditions({audio("a1", "Emma", "Jane Austen"), ebook("e2", "Emma", "Jane Austen"), ebook("e1", "Emma", "Jane Austen")});
        QCOMPARE(out.size(), 2);
        QCOMPARE(find(out, "a1")->ebookItemId, QString("e1"));
        QVERIFY(find(out, "e2"));
    }
    void unmatchedUntouched()
    {
        auto out = mergeEditions({audio("a1", "A", "X"), ebook("e1", "B", "Y")});
        QCOMPARE(out.size(), 2);
        QVERIFY(find(out, "a1")->ebookItemId.isEmpty());
    }
};

QTEST_APPLESS_MAIN(TstMerge)
#include "tst_merge.moc"
