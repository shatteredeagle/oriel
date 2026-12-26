// SPDX-License-Identifier: MIT
#include "chapter_model.h"
#include "library_model.h"
#include "library_view_model.h"
#include <QElapsedTimer>
#include <memory>
#include <QSignalSpy>
#include <QtTest>

using namespace abp;

static BookSummary book(const char *id, const char *title, const char *author, const char *series, double prog,
                        bool fin, qint64 added)
{
    BookSummary b;
    b.bookId = id; b.title = title; b.author = author; b.series = series;
    b.progress = prog; b.isFinished = fin; b.addedAt = added; b.durationSec = 100;
    return b;
}

class TstModels : public QObject {
    Q_OBJECT
    LibraryModel m;
    QStringList titles() const
    {
        QStringList l;
        for (int i = 0; i < m.rowCount(); ++i)
            l << m.data(m.index(i), LibraryModel::TitleRole).toString();
        return l;
    }
private slots:
    void init()
    {
        m.setSearchText({}); m.setFilter(LibraryModel::FilterAll);
        m.setSortKey(LibraryModel::SortTitle); m.setSortDescending(false);
        m.setBooks({book("1", "The Hobbit", "J.R.R. Tolkien", "", 0.5, false, 30),
                    book("2", "Dune", "Frank Herbert", "Dune #1", 1, true, 10),
                    book("3", "Dune Messiah", "Frank Herbert", "Dune #2", 0, false, 20),
                    book("4", "Children of Dune", "Frank Herbert", "Dune #3", 0, false, 40),
                    book("5", "Armada", "Ernest Cline", "", 0.1, false, 50),
                    book("6", "Dune #10 Special", "X", "Dune #10", 0, false, 5)});
    }
    void rolesMatchSpec()
    {
        const auto r = m.roleNames().values();
        for (const char *n : {"bookId", "title", "author", "narrator", "series", "durationSec", "coverUrl", "progress", "isFinished", "addedAt"})
            QVERIFY2(r.contains(n), n);
        QCOMPARE(m.data(m.index(0), LibraryModel::AuthorRole).toString(), QString("Ernest Cline"));   // Armada first
    }
    void sortTitleIgnoresArticle()
    {
        QCOMPARE(titles(), QStringList({"Armada", "Children of Dune", "Dune", "Dune #10 Special", "Dune Messiah", "The Hobbit"}));
        m.setSortDescending(true);
        QCOMPARE(titles().first(), QString("The Hobbit"));
    }
    void sortSeriesNumeric()
    {
        m.setSortKey(LibraryModel::SortSeries);
        // Dune #1, #2, #3, #10 then no-series by title
        QCOMPARE(titles(), QStringList({"Dune", "Dune Messiah", "Children of Dune", "Dune #10 Special", "Armada", "The Hobbit"}));
    }
    void unnumberedVolumesSortLast()
    {
        m.setBooks({book("1", "Aardvark Extras", "A", "Saga", 0, false, 1), book("2", "Saga Two", "A", "Saga #2", 0, false, 2),
                    book("3", "Saga One", "A", "Saga #1", 0, false, 3), book("4", "Saga Ten", "A", "Saga #10", 0, false, 4)});
        m.setSortKey(LibraryModel::SortSeries);
        QCOMPARE(titles(), QStringList({"Saga One", "Saga Two", "Saga Ten", "Aardvark Extras"}));
    }
    void nextInSeriesFollowsTheSequence()
    {
        auto audioless = book("5", "Saga Three Ebook", "A", "Saga #3", 0, false, 5);
        audioless.hasAudio = false;
        m.setBooks({book("1", "Aardvark Extras", "A", "Saga", 0, false, 1), book("2", "Saga Two", "A", "Saga #2", 0, false, 2),
                    book("3", "Saga One", "A", "Saga #1", 0, false, 3), book("4", "Saga Ten", "A", "Saga #10", 0, false, 4), audioless});
        QCOMPARE(m.nextInSeries("3").value("bookId").toString(), QString("2"));
        QCOMPARE(m.nextInSeries("2").value("bookId").toString(), QString("4"));   // the ebook-only #3 is not playable
        QVERIFY(m.nextInSeries("4").isEmpty());                                   // the last one
        QVERIFY(m.nextInSeries("1").isEmpty());                                   // unnumbered
        QVERIFY(m.nextInSeries("nope").isEmpty());
    }
    void sortAuthorAndAdded()
    {
        m.setSortKey(LibraryModel::SortAuthor);
        QCOMPARE(titles().first(), QString("Armada"));
        m.setSortKey(LibraryModel::SortAdded);
        QCOMPARE(titles().first(), QString("Dune #10 Special"));
        m.setSortDescending(true);
        QCOMPARE(titles().first(), QString("Armada"));
    }
    void search()
    {
        m.setSearchText("dune");
        QCOMPARE(m.rowCount(), 4);
        m.setSearchText("herbert messiah");   // words may match different fields
        QCOMPARE(titles(), QStringList({"Dune Messiah"}));
        m.setSearchText("tolkien");
        QCOMPARE(titles(), QStringList({"The Hobbit"}));
        m.setSearchText("Dune #2");           // series
        QCOMPARE(titles(), QStringList({"Dune Messiah"}));
        m.setSearchText("zzz");
        QCOMPARE(m.rowCount(), 0);
        QCOMPARE(m.totalCount(), 6);
    }
    void filters()
    {
        m.setFilter(LibraryModel::FilterInProgress);
        QCOMPARE(titles(), QStringList({"Armada", "The Hobbit"}));
        m.setFilter(LibraryModel::FilterFinished);
        QCOMPARE(titles(), QStringList({"Dune"}));
        m.setFilter(LibraryModel::FilterNotStarted);
        QCOMPARE(m.rowCount(), 3);
    }
    void progressUpdateReflectedInFilter()
    {
        m.setFilter(LibraryModel::FilterInProgress);
        QSignalSpy cnt(&m, &LibraryModel::countChanged);
        m.updateProgress("3", 0.3, false);
        QCOMPARE(m.rowCount(), 3);
        QVERIFY(cnt.count() >= 1);
        m.updateProgress("1", 1.0, true);
        QCOMPARE(m.rowCount(), 2);
        QCOMPARE(m.indexOfBook("1"), -1);
    }
    void progressUpdateCheapWhenUnfiltered()
    {
        QSignalSpy reset(&m, &QAbstractItemModel::modelReset);
        QSignalSpy dc(&m, &QAbstractItemModel::dataChanged);
        m.updateProgress("3", 0.9, false);
        QCOMPARE(reset.count(), 0);
        QCOMPARE(dc.count(), 1);
        QCOMPARE(m.data(m.index(m.indexOfBook("3")), LibraryModel::ProgressRole).toDouble(), 0.9);
    }
    void lastUpdateRole()
    {
        QVERIFY(m.roleNames().values().contains("lastUpdate"));
        const QModelIndex ix = m.index(m.indexOfBook("3"));
        QCOMPARE(m.data(ix, LibraryModel::LastUpdateRole).toLongLong(), 0);
        QSignalSpy dc(&m, &QAbstractItemModel::dataChanged);
        m.updateProgress("3", 0.4, false, 1700000000000LL);
        QCOMPARE(m.data(m.index(m.indexOfBook("3")), LibraryModel::LastUpdateRole).toLongLong(), 1700000000000LL);
        QCOMPARE(dc.count(), 1);
        QVERIFY(dc.first().at(2).value<QList<int>>().contains(LibraryModel::LastUpdateRole));
        m.updateProgress("3", 0.5, false);                       // no timestamp given: keeps the last one
        QCOMPARE(m.data(m.index(m.indexOfBook("3")), LibraryModel::LastUpdateRole).toLongLong(), 1700000000000LL);
    }
    void itemDetailAsksOnceThenAnswersFromCache()
    {
        QSignalSpy asked(&m, &LibraryModel::itemDetailRequested), ready(&m, &LibraryModel::itemDetailReady);
        const QVariant first = m.itemDetail("3");
        QCOMPARE(first.metaType(), QMetaType::fromType<std::nullptr_t>());   // null in QML while loading
        QCOMPARE(asked.count(), 1);
        QCOMPARE(m.itemDetail("3").metaType(), QMetaType::fromType<std::nullptr_t>());
        QCOMPARE(asked.count(), 1);                                          // already in flight: no second request
        m.setItemDetail("3", {{"description", "d"}, {"chapters", QVariantList{QVariantMap{{"title", "One"}, {"startSec", 0}, {"endSec", 10}}}}});
        QCOMPARE(ready.count(), 1);
        QCOMPARE(ready.first().at(0).toString(), QStringLiteral("3"));
        const QVariantMap d = m.itemDetail("3").toMap();
        QCOMPARE(d.value("description").toString(), QStringLiteral("d"));
        QCOMPARE(d.value("chapters").toList().size(), 1);
        QCOMPARE(asked.count(), 1);
        // a failed request may be asked again
        QSignalSpy failed(&m, &LibraryModel::itemDetailFailed);
        m.itemDetail("4");
        m.failPendingDetails();
        QCOMPARE(failed.count(), 1);
        m.itemDetail("4");
        QCOMPARE(asked.count(), 3);
        // refresh forgets the cache and asks the owner to reload
        QSignalSpy refresh(&m, &LibraryModel::refreshRequested);
        m.refresh();
        QCOMPARE(refresh.count(), 1);
        QCOMPARE(m.itemDetail("3").metaType(), QMetaType::fromType<std::nullptr_t>());
    }
    void loadingAndErrorProperties()
    {
        QSignalSpy l(&m, &LibraryModel::loadingChanged), e(&m, &LibraryModel::errorChanged);
        m.setLoading(true); m.setLoading(true);
        m.setError("boom"); m.setError("boom");
        QVERIFY(m.loading());
        QCOMPARE(m.error(), QStringLiteral("boom"));
        QCOMPARE(l.count(), 1);
        QCOMPARE(e.count(), 1);
        QCOMPARE(m.property("loading").toBool(), true);
    }
    // R3U-11: the screens narrow the library through a LibraryViewModel (C++), one per screen, without touching the model's own filter.
    void viewModelNarrowsLikeTheScreens()
    {
        auto *v = qobject_cast<LibraryViewModel *>(m.createView());
        QVERIFY(v);
        std::unique_ptr<LibraryViewModel> own(v);
        auto titlesOf = [&]() { QStringList l; for (int i = 0; i < v->rowCount(); ++i) l << v->data(v->index(i, 0), LibraryModel::TitleRole).toString(); return l; };
        QCOMPARE(v->rowCount(), 6);
        v->setQuery("DUNE herbert");
        QCOMPARE(titlesOf(), QStringList({"Children of Dune", "Dune", "Dune Messiah"}));   // the model's order, every word must match
        QCOMPARE(m.rowCount(), 6);                                                           // the model itself is untouched
        v->setQuery({});
        v->setKind("series"); v->setKindValue("Dune");
        QCOMPARE(v->rowCount(), 4);
        v->setKind("author"); v->setKindValue("Ernest Cline");
        QCOMPARE(titlesOf(), QStringList({"Armada"}));
        v->setKind("continue"); v->setKindValue({});
        QCOMPARE(titlesOf(), QStringList({"Armada", "The Hobbit"}));
        m.updateProgress("5", 1, true);                              // finished: leaves Continue at once (dataChanged)
        QCOMPARE(titlesOf(), QStringList({"The Hobbit"}));
        v->setKind("all"); v->setStatus("finished");
        QCOMPARE(v->rowCount(), 2);                                  // Dune and Armada
        v->setStatus("all");
        v->setQuery("format:ebook");
        QCOMPARE(v->rowCount(), 0);
        QCOMPARE(v->indexOfBook("2"), -1);
        v->setQuery({});
        QVERIFY(v->indexOfBook("2") >= 0);
        QCOMPARE(v->get(v->indexOfBook("2")).value("title").toString(), QString("Dune"));
    }
    // 5,000 books: one keystroke is a C++ walk over the roles. The old QML predicate took 0.6 to 1.4 s per keystroke here (review round 3,
    // R3U-11), so a generous bound still catches a regression to anything JavaScript-like without being flaky on a slow runner.
    void viewModelSearchAtFiveThousandBooks()
    {
        QVector<BookSummary> books;
        for (int i = 0; i < 5000; ++i) {
            BookSummary b = book(qPrintable(QString::number(i)), qPrintable(QStringLiteral("Title %1 of the Long Saga").arg(i)),
                                 qPrintable(QStringLiteral("Author %1").arg(i % 400)), qPrintable(QStringLiteral("Series %1 #%2").arg(i % 300).arg(i % 12)),
                                 (i % 7) / 7.0, i % 11 == 0, i);
            b.narrator = QStringLiteral("Narrator %1").arg(i % 90);
            books.push_back(b);
        }
        LibraryModel big;
        big.setBooks(books);
        LibraryViewModel v;
        v.setSourceModel(&big);
        QCOMPARE(v.rowCount(), 5000);
        QElapsedTimer t;
        const QStringList typed = {"t", "ti", "tit", "titl", "title", "title 4", "title 49", "title 499"};
        qint64 worst = 0, total = 0;
        for (const QString &q : typed) {
            t.restart();
            v.setQuery(q);
            const qint64 ms = t.elapsed();
            worst = std::max(worst, ms); total += ms;
        }
        t.restart();
        v.setQuery({});
        const qint64 clearMs = t.elapsed();
        qInfo().noquote() << QStringLiteral("5000 books: typing 8 keys worst %1 ms, total %2 ms; clearing the search %3 ms").arg(worst).arg(total).arg(clearMs);
        v.setQuery("title 499");
        QCOMPARE(v.rowCount(), 15);          // 499, 1499, 2499, 3499, 4499 and 4990..4999
        QVERIFY2(worst < 400, "one keystroke at 5,000 books must stay far below the 600+ ms of the JavaScript filter");
        QVERIFY2(clearMs < 400, "clearing the search must not walk in JavaScript");
    }
    void chapterModel()
    {
        ChapterModel cm;
        QVERIFY(cm.indexAt(5) == -1);
        cm.setChapters({{7, "A", 0, 100}, {7, "B", 100, 250}, {7, "C", 250, 400}});
        QCOMPARE(cm.rowCount(), 3);
        QCOMPARE(cm.data(cm.index(2), ChapterModel::IndexRole).toInt(), 2);   // re-indexed
        QCOMPARE(cm.data(cm.index(1), ChapterModel::TitleRole).toString(), QString("B"));
        QCOMPARE(cm.data(cm.index(1), ChapterModel::EndSecRole).toDouble(), 250.0);
        QCOMPARE(cm.indexAt(0), 0);
        QCOMPARE(cm.indexAt(99.9), 0);
        QCOMPARE(cm.indexAt(100), 1);
        QCOMPARE(cm.indexAt(9999), 2);
        QCOMPARE(cm.indexAt(-3), 0);
    }
};
QTEST_MAIN(TstModels)
#include "tst_models.moc"
