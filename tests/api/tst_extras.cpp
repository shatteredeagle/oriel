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

    // ---- ebooks
    void ebookOnlyItemsAreRecognised()
    {
        // library listing shape: an ebook-only item has no tracks and an ebookFormat
        const QJsonObject ebook{{"id", "e1"}, {"addedAt", 5}, {"mediaType", "book"}, {"media", QJsonObject{
            {"metadata", QJsonObject{{"title", "Read Me"}, {"authorName", "A. Writer"}}},
            {"numTracks", 0}, {"numAudioFiles", 0}, {"duration", 0}, {"ebookFormat", "epub"}}}};
        const BookSummary b = parse::bookSummary(ebook);
        QVERIFY(!b.hasAudio);
        QCOMPARE(b.ebookFormat, QStringLiteral("epub"));
        // an audiobook that also carries an ebook keeps its audio
        const QJsonObject both{{"id", "e2"}, {"mediaType", "book"}, {"media", QJsonObject{
            {"metadata", QJsonObject{{"title", "Both"}}}, {"numTracks", 3}, {"numAudioFiles", 3}, {"duration", 3600}, {"ebookFormat", "epub"}}}};
        QVERIFY(parse::bookSummary(both).hasAudio);
        // an item without those keys (older listings, fixtures) is an audiobook
        QVERIFY(parse::bookSummary(QJsonObject{{"id", "e3"}, {"media", QJsonObject{{"metadata", QJsonObject{{"title", "Old"}}}}}}).hasAudio);
        // the expanded item names the file instead
        const QJsonObject expanded{{"id", "e4"}, {"media", QJsonObject{{"metadata", QJsonObject{{"title", "X"}}}, {"numTracks", 0},
            {"ebookFile", QJsonObject{{"metadata", QJsonObject{{"ext", ".PDF"}}}}}}}};
        QCOMPARE(parse::bookSummary(expanded).ebookFormat, QStringLiteral("pdf"));
    }
    void ebookProgressIsParsed()
    {
        const auto m = parse::mediaProgress(QJsonArray{QJsonObject{{"libraryItemId", "e1"}, {"progress", 0}, {"ebookProgress", 0.42},
            {"ebookLocation", "epubcfi(/6/14!/4/2/1:3)"}, {"id", "p1"}}, QJsonObject{{"libraryItemId", "e2"}, {"ebookProgress", 7}}});
        QCOMPARE(m.value("e1").ebookProgress, 0.42);
        QCOMPARE(m.value("e1").ebookLocation, QStringLiteral("epubcfi(/6/14!/4/2/1:3)"));
        QCOMPARE(m.value("e2").ebookProgress, 1.0);       // clamped
        QVERIFY(m.value("e2").ebookLocation.isEmpty());
    }
    void fetchEbookGetsSavedPositionFirst()
    {
        srv->ebookProgress = QJsonObject{{"id", "p9"}, {"ebookLocation", "epubcfi(/6/4!/4/1:0)"}, {"ebookProgress", 0.1}};
        QSignalSpy got(c, &AbsClient::ebookReady);
        c->fetchEbook("e1");
        QTRY_COMPARE(got.size(), 1);
        QCOMPARE(got.at(0).at(1).toByteArray(), srv->ebookBytes);
        QCOMPARE(c->progressFor("e1").ebookLocation, QStringLiteral("epubcfi(/6/4!/4/1:0)"));
        QCOMPARE(srv->seen.first().path, QByteArray("/api/me/progress/e1"));      // position before the file
    }
    void fetchEbookWorksWhenNeverOpened()
    {
        QSignalSpy got(c, &AbsClient::ebookReady);
        QSignalSpy bad(c, &AbsClient::requestFailed);
        c->fetchEbook("e1");                          // progress answers 404: not an error
        QTRY_COMPARE(got.size(), 1);
        QCOMPARE(bad.size(), 0);
        QVERIFY(c->progressFor("e1").ebookLocation.isEmpty());
    }
    void saveEbookProgressPatches()
    {
        QSignalSpy done(c, &AbsClient::ebookProgressSaved);
        c->saveEbookProgress("e1", "epubcfi(/6/8!/4/2/1:9)", 0.375);
        QTRY_COMPARE(done.size(), 1);
        const auto r = srv->last();
        QCOMPARE(r.method, QByteArray("PATCH"));
        QCOMPARE(r.path, QByteArray("/api/me/progress/e1"));
        QCOMPARE(r.json().value("ebookLocation").toString(), QStringLiteral("epubcfi(/6/8!/4/2/1:9)"));
        QCOMPARE(r.json().value("ebookProgress").toDouble(), 0.375);
        QVERIFY(!r.json().contains("isFinished"));     // never touch the flag an audiobook may have set
        c->saveEbookProgress("e1", "epubcfi(/6/8!/4/2/1:9)", 1.7, 1);
        QTRY_COMPARE(done.size(), 2);
        QCOMPARE(srv->last().json().value("ebookProgress").toDouble(), 1.0);   // clamped
        QVERIFY(srv->last().json().value("isFinished").toBool());
        QCOMPARE(c->progressFor("e1").ebookProgress, 1.0);
    }
    void fetchEbookPositionAlone()
    {
        srv->ebookProgress = QJsonObject{{"id", "p9"}, {"ebookLocation", "epubcfi(/6/4!/4/1:0)"}, {"ebookProgress", 0.1}, {"lastUpdate", 5000.0}};
        QSignalSpy got(c, &AbsClient::ebookPositionFetched);
        c->fetchEbookPosition("e1");
        QTRY_COMPARE(got.size(), 1);
        QVERIFY(got.at(0).at(1).toBool());
        QCOMPARE(c->progressFor("e1").lastUpdate, qint64(5000));
        QCOMPARE(srv->count("GET", "/api/items/"), 0);                 // the file is not fetched
    }
    void fetchEbookPositionOfflineReportsNotAnswered()
    {
        const QUrl dead = srv->url();
        delete srv; srv = nullptr;                                     // server gone
        c->setServerUrl(dead);
        QSignalSpy got(c, &AbsClient::ebookPositionFetched);
        c->fetchEbookPosition("e1", 1500);
        QTRY_COMPARE_WITH_TIMEOUT(got.size(), 1, 5000);
        QVERIFY(!got.at(0).at(1).toBool());
    }
    void syncUploadsWhenServerIsOlder()
    {
        srv->ebookProgress = QJsonObject{{"id", "p9"}, {"ebookLocation", "epubcfi(/6/4!/4/1:0)"}, {"ebookProgress", 0.1}, {"lastUpdate", 1000.0}};
        // saved at t=9000 against a server row of t=1000: a margin far above the skew estimate's error (the Date header is whole seconds)
        QSignalSpy ok(c, &AbsClient::ebookProgressDelivered);
        c->syncEbookProgress("e1", "epubcfi(/6/8!/4/2/1:9)", 0.4, -1, 9000);
        QTRY_COMPARE(ok.size(), 1);
        QCOMPARE(ok.at(0).at(1).toString(), QStringLiteral("epubcfi(/6/8!/4/2/1:9)"));
        QCOMPARE(srv->ebookProgress.value("ebookLocation").toString(), QStringLiteral("epubcfi(/6/8!/4/2/1:9)"));
    }
    void syncUploadsWhenNeverOpenedOnTheServer()
    {
        QSignalSpy ok(c, &AbsClient::ebookProgressDelivered);          // 404 on the check: nothing to protect
        c->syncEbookProgress("e1", "epubcfi(/6/8!/4/2/1:9)", 0.4, -1, 2000);
        QTRY_COMPARE(ok.size(), 1);
    }
    void syncNeverOverwritesANewerPositionFromAnotherDevice()
    {
        srv->ebookProgress = QJsonObject{{"id", "p9"}, {"ebookLocation", "epubcfi(/6/20!/4/1:0)"}, {"ebookProgress", 0.8}, {"lastUpdate", 9000.0}};
        QSignalSpy sup(c, &AbsClient::ebookPositionSuperseded);
        QSignalSpy ok(c, &AbsClient::ebookProgressDelivered);
        c->syncEbookProgress("e1", "epubcfi(/6/8!/4/2/1:9)", 0.4, -1, 2000);   // read here at t=2000, there at t=9000
        QTRY_COMPARE(sup.size(), 1);
        QCOMPARE(ok.size(), 0);
        QCOMPARE(srv->count("PATCH", "/api/me/progress/"), 0);                 // nothing was written
        QCOMPARE(srv->ebookProgress.value("ebookLocation").toString(), QStringLiteral("epubcfi(/6/20!/4/1:0)"));
        QCOMPARE(c->progressFor("e1").ebookLocation, QStringLiteral("epubcfi(/6/20!/4/1:0)"));   // the cache follows the server
    }
    void syncFailureKeepsThePosition()
    {
        srv->forceStatus = 500;
        QSignalSpy bad(c, &AbsClient::ebookProgressFailed);
        c->syncEbookProgress("e1", "epubcfi(/6/8!/4/2/1:9)", 0.4, -1, 2000);
        QTRY_COMPARE(bad.size(), 1);
        QCOMPARE(bad.at(0).at(1).toString(), QStringLiteral("epubcfi(/6/8!/4/2/1:9)"));
    }
    void failedSaveReportsTheLocation()
    {
        srv->forceStatus = 503;
        QSignalSpy bad(c, &AbsClient::ebookProgressFailed);
        c->saveEbookProgress("e1", "epubcfi(/6/2!/4/1:1)", 0.2);
        QTRY_COMPARE(bad.size(), 1);
    }
    void libraryModelKnowsEbookOnlyItems()
    {
        LibraryModel m;
        BookSummary a = bk("a", "Audio", "X", "", 3600);
        BookSummary e = bk("e", "Ebook", "X", "", 0);
        e.hasAudio = false;
        e.ebookFormat = "epub";
        BookSummary both = bk("b", "Both", "X", "", 100);
        both.ebookFormat = "epub";
        m.setBooks({a, e, both});
        QVERIFY(!m.isEbookOnly("a"));
        QVERIFY(m.isEbookOnly("e"));
        QVERIFY(!m.isEbookOnly("b"));
        QVERIFY(!m.isEbookOnly("missing"));
        QVERIFY(m.hasEbook("e") && m.hasEbook("b"));       // ebook-only and audio+ebook both have one
        QVERIFY(!m.hasEbook("a") && !m.hasEbook("missing"));
        QVERIFY(m.roleNames().values().contains("hasEbook"));
        QVERIFY(m.data(m.index(m.indexOfBook("b")), LibraryModel::HasEbookRole).toBool());
        QCOMPARE(m.ebookFormat("e"), QStringLiteral("epub"));
        QVERIFY(m.roleNames().values().contains("hasAudio"));
        const int row = m.indexOfBook("e");
        QVERIFY(row >= 0);
        QVERIFY(!m.data(m.index(row), LibraryModel::HasAudioRole).toBool());
    }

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
        QCOMPARE(cat.libraries()->rowCount(), 3);                 // "All libraries" + 2 book libraries; podcasts hidden
        QCOMPARE(cat.currentLibraryId(), LibraryCatalog::AllLibrariesId);
        QCOMPARE(cat.currentLibraryName(), QString("All libraries"));
        QCOMPARE(books.totalCount(), 69);                         // both libraries, merged (no title pairs here)
        cat.selectLibrary("lib");
        QCOMPARE(books.totalCount(), 0);
        QTRY_COMPARE(loaded.count(), 2);
        QCOMPARE(books.totalCount(), 67);
        cat.selectLibrary("lib2");
        QCOMPARE(books.totalCount(), 0);                          // cleared while loading
        QTRY_COMPARE(loaded.count(), 3);
        QCOMPARE(cat.currentIndex(), 2);
        QCOMPARE(books.totalCount(), 2);
        QCOMPARE(cat.preferredLibraryId(), QString("lib2"));
        cat.selectLibrary("nope");                                // unknown id ignored
        QCOMPARE(cat.currentLibraryId(), QString("lib2"));
        QVERIFY(cat.libraries()->roleNames().values().contains("libraryId"));
    }
    void modelEbookCompanionAndFormatTokens()
    {
        BookSummary a = bk("a", "Emma", "Jane Austen", "", 100);
        a.ebookFormat = "epub"; a.ebookItemId = "e"; a.ebookProgress = 0.25;
        BookSummary plain = bk("p", "Plain", "Someone", "", 100);
        BookSummary eo = bk("o", "Only", "Else", "", 0);
        eo.hasAudio = false; eo.ebookFormat = "epub"; eo.ebookItemId = "o";
        LibraryModel m;
        m.setBooks({a, plain, eo});
        QCOMPARE(m.ebookItemIdOf("a"), QString("e"));
        QCOMPARE(m.ebookItemIdOf("p"), QString("p"));
        QCOMPARE(m.ebookItemIdOf("unknown"), QString("unknown"));    // passes an ebook item id through
        QVERIFY(m.roleNames().values().contains("ebookItemId") && m.roleNames().values().contains("ebookProgress"));
        m.updateEbookProgress("e", 0.5);                             // keyed by the ebook item's id
        QCOMPARE(m.data(m.index(m.indexOfBook("a")), LibraryModel::EbookProgressRole).toDouble(), 0.5);
        m.setSearchText("format:ebook");
        QCOMPARE(m.rowCount(), 2);
        m.setSearchText("format:audio");
        QCOMPARE(m.rowCount(), 2);
        m.setSearchText("format:ebook emma");
        QCOMPARE(m.rowCount(), 1);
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
    void coverCacheRemembersMissingCoversPerId()
    {
        // R2-13: an item without a cover (404) is asked for once per run; its failure must not release other pending requests
        QTemporaryDir dir;
        srv->missingCovers = {QStringLiteral("nocover")};
        CoverCache cache(c, dir.path());
        QSignalSpy ready(&cache, &CoverCache::coverReady);
        cache.request("nocover", 0);
        cache.request("hascover", 0);
        QTRY_COMPARE(ready.count(), 1);
        QCOMPARE(ready.first().at(0).toString(), QString("hascover"));
        QTRY_COMPARE(srv->count("GET", "/api/items/nocover/cover"), 1);
        QCOMPARE(srv->count("GET", "/api/items/hascover/cover"), 1);   // not requested twice
        cache.request("nocover", 0);
        QVERIFY(cache.url("nocover", 0).isEmpty());                    // placeholder; the view does not fetch it either
        QTest::qWait(100);
        QCOMPARE(srv->count("GET", "/api/items/nocover/cover"), 1);
        cache.clear();                                                 // a new run (or a cleared cache) asks again
        cache.request("nocover", 0);
        QTRY_COMPARE(srv->count("GET", "/api/items/nocover/cover"), 2);
        srv->missingCovers.clear();
    }
    void coverCacheKeepsItsSizeInMemory()
    {
        QTemporaryDir dir;
        srv->coverBytes = QByteArray(1000, 'y');
        CoverCache cache(c, dir.path());
        cache.setMaxBytes(1500);
        QSignalSpy ready(&cache, &CoverCache::coverReady);
        cache.request("p", 0);
        QTRY_COMPARE(ready.count(), 1);
        QVERIFY(cache.cachedUrl("p", 0).isValid());
        const QString path = cache.cachedUrl("p", 0).toLocalFile();
        // touched once per run: a later mtime change is not overwritten by another cachedUrl()
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadWrite));
        const QDateTime old = QDateTime::currentDateTime().addDays(-3);
        f.setFileTime(old, QFileDevice::FileModificationTime);
        f.close();
        QVERIFY(cache.cachedUrl("p", 0).isValid());
        QVERIFY(QFileInfo(path).lastModified() < QDateTime::currentDateTime().addDays(-2));
        cache.request("q", 0);
        QTRY_COMPARE(ready.count(), 2);
        QVERIFY(cache.totalBytes() <= 1500);                           // 2000 written: the oldest (p) went
        QVERIFY(!cache.cachedUrl("p", 0).isValid());
        QVERIFY(cache.cachedUrl("q", 0).isValid());
    }
    void coverCacheAdoptsALocalCover()
    {
        // A downloaded book's own cover is copied into the cache slot so file readers (Android's CoverProvider) find it offline.
        QTemporaryDir dir, src;
        QFile orig(src.filePath("cover.jpg"));
        QVERIFY(orig.open(QIODevice::WriteOnly));
        orig.write("jpegbytes");
        orig.close();
        CoverCache cache(c, dir.path());
        QVERIFY(!cache.cachedUrl("bookA", 512).isValid());
        QVERIFY(cache.adopt("bookA", 512, orig.fileName()));
        const QUrl u = cache.cachedUrl("bookA", 512);
        QVERIFY(u.isLocalFile());
        QFile got(u.toLocalFile());
        QVERIFY(got.open(QIODevice::ReadOnly));
        QCOMPARE(got.readAll(), QByteArray("jpegbytes"));
        QVERIFY(cache.adopt("bookA", 512, orig.fileName()));                 // already there: still true
        QVERIFY(!cache.adopt("../bad", 512, orig.fileName()));              // unsafe id
        QVERIFY(!cache.adopt("bookB", 512, src.filePath("missing.jpg")));   // missing source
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
