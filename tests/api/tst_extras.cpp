// SPDX-License-Identifier: MIT
// Bookmarks, multi-library catalog, grouping, extra sort keys, cover cache, progress reset (mock server).
#include "bookmark_model.h"
#include "cover_cache.h"
#include "library_catalog.h"
#include "mock_server.h"
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace abp;

static BookSummary bk(const char *id, const char *title, const char *author, const char *series, double dur, double prog = 0)
{
    BookSummary b;
    b.bookId = id; b.title = title; b.author = author; b.series = series; b.durationSec = dur; b.progress = prog;
    b.coverUrl = QUrl(QStringLiteral("http://x/%1").arg(id));
    return b;
}

class TstExtras : public QObject {
    Q_OBJECT
    MockAbs *srv = nullptr;
    AbsClient *c = nullptr;
    QStringList titles(const QAbstractItemModel &m) const
    {
        QStringList l;
        for (int i = 0; i < m.rowCount(); ++i)
            l << m.index(i, 0).data(Qt::DisplayRole).toString();
        return l;
    }
private slots:
    void init()
    {
        srv = new MockAbs(this);
        srv->bookmarks = QJsonArray{QJsonObject{{"libraryItemId", "b1"}, {"time", 300}, {"title", "Later"}, {"createdAt", 5}},
                                    QJsonObject{{"libraryItemId", "b1"}, {"time", 20}, {"title", "Early"}, {"createdAt", 4}},
                                    QJsonObject{{"libraryItemId", "other"}, {"time", 1}, {"title", "Nope"}, {"createdAt", 1}}};
        c = new AbsClient(this);
        c->setServerUrl(srv->url());
        c->setToken(QString::fromLatin1(MockAbs::kToken));
    }
    void cleanup() { delete c; delete srv; }

    // ---- bookmarks
    void bookmarkModelLoadsSortedPerBook()
    {
        BookmarkModel m(c);
        QSignalSpy cnt(&m, &BookmarkModel::countChanged);
        m.setBookId("b1");
        QTRY_COMPARE(m.rowCount(), 2);
        QCOMPARE(titles(m), QStringList({"Early", "Later"}));
        QCOMPARE(m.data(m.index(1), BookmarkModel::TimeSecRole).toDouble(), 300.0);
        QCOMPARE(m.data(m.index(0), BookmarkModel::CreatedAtRole).toLongLong(), 4LL);
        for (const char *r : {"title", "timeSec", "createdAt"})
            QVERIFY(m.roleNames().values().contains(r));
    }
    void bookmarkCreateRenameDelete()
    {
        BookmarkModel m(c);
        m.setBookId("b1");
        QTRY_COMPARE(m.rowCount(), 2);
        m.add("Mine", 100.9);                     // whole seconds on the wire
        QTRY_COMPARE(m.rowCount(), 3);
        QCOMPARE(titles(m), QStringList({"Early", "Mine", "Later"}));
        const auto post = srv->last();
        QCOMPARE(post.method, QByteArray("POST"));
        QCOMPARE(post.path, QByteArray("/api/me/item/b1/bookmark"));
        QCOMPARE(post.json().value("time").toDouble(), 100.0);
        m.rename(1, "Renamed");
        QTRY_COMPARE(titles(m).value(1), QString("Renamed"));
        QCOMPARE(srv->last().method, QByteArray("PATCH"));
        m.remove(0);
        QTRY_COMPARE(m.rowCount(), 2);
        QCOMPARE(srv->last().method, QByteArray("DELETE"));
        QCOMPARE(srv->last().path, QByteArray("/api/me/item/b1/bookmark/20"));
        QCOMPARE(titles(m), QStringList({"Renamed", "Later"}));
        QVERIFY(srv->last().headers.value("authorization").startsWith("Bearer "));
    }
    void bookmarkDefaultTitle()
    {
        QCOMPARE(BookmarkModel::defaultTitle(3725), QString("Bookmark at 1:02:05"));
        BookmarkModel m(c);
        m.setBookId("b2");
        QTRY_VERIFY(srv->count("GET", "/api/me") >= 1);
        m.add("  ", 61);
        QTRY_COMPARE(m.rowCount(), 1);
        QCOMPARE(titles(m), QStringList({"Bookmark at 0:01:01"}));
    }
    void bookmarkFailureReported()
    {
        QSignalSpy f(c, &AbsClient::requestFailed);
        c->renameBookmark("b1", 999, "x");        // no such bookmark -> 404 from the mock
        QVERIFY(f.wait());
        QCOMPARE(f.first().at(0).toString(), QString("bookmarks"));
    }
    void bookmarkModelWithoutClientIsInert()
    {
        BookmarkModel m;
        m.setBookId("x");
        m.add("a", 1);
        m.remove(0);
        QCOMPARE(m.rowCount(), 0);
    }

    // ---- progress reset
    void resetProgressUsesProgressId()
    {
        QSignalSpy me(c, &AbsClient::progressReady);
        c->fetchMe();
        QVERIFY(me.wait());
        QSignalSpy done(c, &AbsClient::progressReset);
        c->resetProgress("dc203264-9cec-5164-95fb-ee1df9462ecd");
        QVERIFY(done.wait());
        QCOMPARE(srv->deletedProgress, QString("mp1"));
        QSignalSpy f(c, &AbsClient::requestFailed);
        c->resetProgress("dc203264-9cec-5164-95fb-ee1df9462ecd");   // already gone
        QCOMPARE(f.count(), 1);
    }

    // ---- multi library
    void catalogListsBookLibrariesAndSwitches()
    {
        srv->multiLib = true;
        LibraryModel books;
        LibraryCatalog cat(c, &books);
        QSignalSpy loaded(&cat, &LibraryCatalog::itemsLoaded);
        cat.refresh();
        QVERIFY(cat.loading());
        QTRY_COMPARE(loaded.count(), 1);
        QVERIFY(!cat.loading());
        QCOMPARE(cat.libraries()->rowCount(), 2);                 // podcast library hidden
        QCOMPARE(cat.currentLibraryId(), QString("lib"));
        QCOMPARE(cat.currentLibraryName(), QString("Audiobooks"));
        QCOMPARE(books.totalCount(), 67);
        cat.selectLibrary("lib2");
        QCOMPARE(books.totalCount(), 0);                          // cleared while loading
        QTRY_COMPARE(loaded.count(), 2);
        QCOMPARE(cat.currentIndex(), 1);
        QCOMPARE(books.totalCount(), 2);
        QCOMPARE(cat.preferredLibraryId(), QString("lib2"));
        cat.selectLibrary("nope");                                // unknown id ignored
        QCOMPARE(cat.currentLibraryId(), QString("lib2"));
        QVERIFY(cat.libraries()->roleNames().values().contains("libraryId"));
    }
    void catalogHonoursPreferredAndReportsErrors()
    {
        srv->multiLib = true;
        LibraryModel books;
        LibraryCatalog cat(c, &books);
        cat.setPreferredLibraryId("lib2");
        QSignalSpy loaded(&cat, &LibraryCatalog::itemsLoaded);
        cat.refresh();
        QTRY_COMPARE(loaded.count(), 1);
        QCOMPARE(cat.currentLibraryId(), QString("lib2"));
        srv->forceStatus = 500;
        cat.reloadItems();
        QTRY_VERIFY(!cat.error().isEmpty());
        QVERIFY(!cat.loading());
    }

    // ---- sort keys and grouping
    void sortKeyNamesAndOrder()
    {
        LibraryModel m;
        m.setBooks({bk("1", "B", "x", "", 300), bk("2", "A", "y", "", 100), bk("3", "C", "z", "", 200)});
        QCOMPARE(m.sortKeys(), QStringList({"title", "author", "series", "added", "progress", "duration"}));
        m.setSortKeyName("duration");
        QCOMPARE(m.sortKey(), LibraryModel::SortDuration);
        QCOMPARE(titles(m), QStringList({"A", "C", "B"}));
        m.setSortOrder(Qt::DescendingOrder);
        QCOMPARE(titles(m), QStringList({"B", "C", "A"}));
        QCOMPARE(m.sortOrder(), Qt::DescendingOrder);
        m.setSortKeyName("bogus");                                // ignored
        QCOMPARE(m.sortKeyName(), QString("duration"));
        m.setSortKeyName("Title");
        m.setSortOrder(Qt::AscendingOrder);
        QCOMPARE(titles(m), QStringList({"A", "B", "C"}));
    }
    void seriesAndAuthorGroups()
    {
        LibraryModel m;
        m.setBooks({bk("1", "Dune Messiah", "Frank Herbert", "Dune #2", 20), bk("2", "Dune", "Frank Herbert", "Dune #1", 10),
                    bk("3", "Good Omens", "Mark Twain, Terry Pratchett", "", 5),
                    bk("4", "Guards", "Terry Pratchett", "Discworld #8, City Watch #1", 7),
                    bk("5", "Lone", "Solo", "", 1)});
        GroupModel *s = m.seriesGroups();
        QCOMPARE(titles(*s), QStringList({"City Watch", "Discworld", "Dune"}));
        QCOMPARE(s->bookIds("Dune"), QStringList({"2", "1"}));    // volume order, not title order
        const int d = s->indexOfGroup("Dune");
        QCOMPARE(s->index(d).data(GroupModel::CountRole).toInt(), 2);
        QCOMPARE(s->index(d).data(GroupModel::DurationSecRole).toDouble(), 30.0);
        QCOMPARE(s->index(d).data(GroupModel::CoverUrlRole).toUrl(), QUrl("http://x/2"));
        GroupModel *a = m.authorGroups();
        QCOMPARE(titles(*a), QStringList({"Frank Herbert", "Mark Twain", "Solo", "Terry Pratchett"}));
        QCOMPARE(a->bookIds("Terry Pratchett").size(), 2);
        for (const char *r : {"name", "count", "bookIds", "coverUrl"})
            QVERIFY(s->roleNames().values().contains(r));
    }
    void groupFiltersNarrowTheView()
    {
        LibraryModel m;
        m.setBooks({bk("1", "Dune Messiah", "Frank Herbert", "Dune #2", 20), bk("2", "Dune", "Frank Herbert", "Dune #1", 10),
                    bk("4", "Guards", "Terry Pratchett", "Discworld #8", 7)});
        m.setSeriesFilter("Dune");
        QCOMPARE(m.rowCount(), 2);
        m.setSeriesFilter({});
        m.setAuthorFilter("Terry Pratchett");
        QCOMPARE(titles(m), QStringList({"Guards"}));
        m.setAuthorFilter({});
        QCOMPARE(m.rowCount(), 3);
        m.setBooks({});
        QCOMPARE(m.seriesGroups()->rowCount(), 0);
    }

    // ---- cover cache
    void coverCacheStoresAndServesFromDisk()
    {
        QTemporaryDir dir;
        CoverCache cache(c, dir.path());
        QVERIFY(!cache.cachedUrl("book1", 200).isValid());
        QSignalSpy ready(&cache, &CoverCache::coverReady);
        const QUrl first = cache.url("book1", 200);               // remote url while downloading
        QCOMPARE(first.scheme(), QString("http"));
        QVERIFY(ready.wait());
        const QUrl local = ready.first().at(2).toUrl();
        QVERIFY(local.isLocalFile());
        QFile f(local.toLocalFile());
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), srv->coverBytes);
        QCOMPARE(cache.url("book1", 200), local);                 // now served from disk
        const int gets = srv->count("GET", "/api/items/book1/cover");
        cache.request("book1", 200);                              // cached: no new request
        QCOMPARE(srv->count("GET", "/api/items/book1/cover"), gets);
        QCOMPARE(ready.count(), 2);
        // token goes in the header, not the URL
        QVERIFY(!srv->seen.last().path.contains("token"));
        QVERIFY(srv->seen.last().headers.value("authorization").startsWith("Bearer "));
        QVERIFY(cache.totalBytes() > 0);
    }
    void coverCacheEvictsOldestOverCap()
    {
        QTemporaryDir dir;
        srv->coverBytes = QByteArray(1000, 'x');
        CoverCache cache(c, dir.path());
        cache.setMaxBytes(2500);
        QSignalSpy ready(&cache, &CoverCache::coverReady);
        for (const char *id : {"a", "b", "c"}) {
            cache.request(id, 0);
            QTRY_VERIFY(!cache.cachedUrl(id, 0).isValid() == false);
            QTest::qWait(1100);                                   // distinct mtimes
        }
        QVERIFY(cache.totalBytes() <= 2500);
        QVERIFY(!cache.cachedUrl("a", 0).isValid());              // oldest evicted
        QVERIFY(cache.cachedUrl("c", 0).isValid());
        cache.clear();
        QCOMPARE(cache.totalBytes(), 0);
    }
    void coverCacheRejectsUnsafeIds()
    {
        QTemporaryDir dir;
        CoverCache cache(c, dir.path());
        cache.request("../../etc/passwd", 0);
        QVERIFY(!cache.cachedUrl("../../etc/passwd", 0).isValid());
        QCOMPARE(srv->count("GET", "/api/items/"), 0);
    }
};

QTEST_MAIN(TstExtras)
#include "tst_extras.moc"
