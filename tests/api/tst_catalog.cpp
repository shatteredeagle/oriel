// SPDX-License-Identifier: MIT
// Catalog search ranking, catalog persistence (round trip, corrupt file, token never on disk, refresh replaces)
// and the browse snapshot (shape, caps, determinism, round trip).
#include "browse_snapshot.h"
#include "catalog_search.h"
#include "catalog_store.h"
#include "library_catalog.h"
#include "mock_server.h"
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace abp;

static BookSummary bk(const QString &id, const QString &title, const QString &author = {}, const QString &series = {},
                      const QString &narrator = {}, double prog = 0, bool fin = false)
{
    BookSummary b;
    b.bookId = id; b.title = title; b.author = author; b.series = series; b.narrator = narrator;
    b.progress = prog; b.isFinished = fin; b.durationSec = 3600;
    return b;
}

static QStringList ids(const QVector<BookSummary> &all, const QVector<SearchHit> &hits)
{
    QStringList l;
    for (const SearchHit &h : hits) l << all.at(h.index).bookId;
    return l;
}

class TstCatalog : public QObject {
    Q_OBJECT
private slots:
    // ---- search
    void foldText_data()
    {
        QTest::addColumn<QString>("in"); QTest::addColumn<QString>("out");
        QTest::newRow("case") << "The HOBBIT" << "the hobbit";
        QTest::newRow("diacritics") << QString::fromUtf8("Pr\xc3\xa4tchett, T\xc3\xa9rry") << "pratchett terry";
        QTest::newRow("punct") << "  Dune:  Messiah!! " << "dune messiah";
        QTest::newRow("empty") << "" << "";
    }
    void foldText()
    {
        QFETCH(QString, in); QFETCH(QString, out);
        QCOMPARE(abp::foldText(in), out);
    }
    void searchRanking()
    {
        const QVector<BookSummary> all{
            bk("narr", "Quiet Book", "Someone", "", "Dune Reader"),
            bk("ser", "Messiah", "F. Herbert", "Dune Chronicles #2"),
            bk("auth", "Other", "Dune Author"),
            bk("contains", "The Children of Dune Part"),
            bk("word", "Children Of Dune"),            // "dune" starts a title word
            bk("prefix", "Dune Messiah"),
            bk("exact", "Dune"),
        };
        const auto hits = searchBooks(all, "dune");
        // exact(1000) > prefix(800) > word(600) = word(600) > author(400) > series(300) > narrator(200)
        const QStringList order = ids(all, hits);
        QCOMPARE(order.mid(0, 2), (QStringList{"exact", "prefix"}));
        QCOMPARE(order.mid(2, 2), (QStringList{"word", "contains"}));   // equal score: title order (children of dune < the ...)
        QCOMPARE(order.mid(4), (QStringList{"auth", "ser", "narr"}));
        QCOMPARE(hits[0].score, 1000);
        QCOMPARE(hits[0].field, SearchHit::Title);
        QCOMPARE(hits[4].field, SearchHit::Author);
        QCOMPARE(hits[5].field, SearchHit::Series);
        QCOMPARE(hits[6].field, SearchHit::Narrator);
    }
    void searchCaseDiacriticsAndWords()
    {
        const QVector<BookSummary> all{bk("a", "Guards! Guards!", QString::fromUtf8("Terry Pr\xc3\xa4tchett")), bk("b", "Other", "Nobody")};
        QCOMPARE(ids(all, searchBooks(all, "PRATCHETT")), (QStringList{"a"}));
        QCOMPARE(ids(all, searchBooks(all, "guards guards")), (QStringList{"a"}));   // all words, title contains
        QCOMPARE(ids(all, searchBooks(all, "terry guards")), (QStringList{"a"}));    // spread over fields: mixed
        QCOMPARE(searchBooks(all, "terry guards")[0].field, SearchHit::Mixed);
        QVERIFY(searchBooks(all, "zzz").isEmpty());
    }
    void searchTieBreaksUnfinishedFirst()
    {
        const QVector<BookSummary> all{bk("done", "Dune", "A", "", "", 1, true), bk("mid", "Dune", "A", "", "", 0.5), bk("new", "Dune", "A")};
        QCOMPARE(ids(all, searchBooks(all, "dune")), (QStringList{"mid", "new", "done"}));
    }
    void searchEmptyQueryAndFormat()
    {
        BookSummary eb = bk("e", "Ebook Only"); eb.hasAudio = false; eb.ebookFormat = "epub";
        BookSummary both = bk("both", "Both"); both.ebookFormat = "epub";
        const QVector<BookSummary> all{bk("a", "Audio Only"), eb, both};
        QVERIFY(searchBooks(all, "").isEmpty());
        QVERIFY(searchBooks(all, "   ").isEmpty());
        QCOMPARE(ids(all, searchBooks(all, "format:ebook")), (QStringList{"both", "e"}));
        QCOMPARE(ids(all, searchBooks(all, "format:audio")), (QStringList{"a", "both"}));
        QCOMPARE(ids(all, searchBooks(all, "only format:ebook")), (QStringList{"e"}));
        QCOMPARE(ids(all, searchBooks(all, "only format:audio")), (QStringList{"a"}));
        QCOMPARE(searchBooks(all, "o", 1).size(), 1);                                 // limit
    }

    // ---- store
    void storeRoundTrip()
    {
        CatalogState s;
        s.libraries = {{"all", "All libraries", "book"}, {"l1", "Books", "book"}};
        s.currentLibraryId = "all";
        s.savedAt = 123456;
        BookSummary b = bk("i1", "T", "A", "S #1", "N", 0.25);
        b.ebookFormat = "epub"; b.ebookProgress = 0.5; b.ebookLocation = "epubcfi(/6/2)"; b.ebookItemId = "i2";
        b.addedAt = 99; b.hasAudio = false; b.coverUrl = QUrl("http://x/api/items/i1/cover?token=SECRET");
        s.books = {b, bk("i2", "U")};
        const QByteArray json = catalogToJson(s);
        QVERIFY(!json.contains("SECRET"));
        QVERIFY(!json.contains("token"));
        const auto r = catalogFromJson(json);
        QVERIFY(r);
        QCOMPARE(r->libraries.size(), 2);
        QCOMPARE(r->libraries[1].name, QString("Books"));
        QCOMPARE(r->currentLibraryId, QString("all"));
        QCOMPARE(r->savedAt, qint64(123456));
        QCOMPARE(r->books.size(), 2);
        const BookSummary &c = r->books[0];
        QCOMPARE(c.title, QString("T")); QCOMPARE(c.author, QString("A")); QCOMPARE(c.series, QString("S #1"));
        QCOMPARE(c.progress, 0.25); QCOMPARE(c.ebookFormat, QString("epub")); QCOMPARE(c.ebookProgress, 0.5);
        QCOMPARE(c.ebookLocation, QString("epubcfi(/6/2)")); QCOMPARE(c.ebookItemId, QString("i2")); QCOMPARE(c.addedAt, qint64(99));
        QVERIFY(!c.hasAudio);
        QCOMPARE(catalogToJson(*r), json);   // stable
    }
    void storeRejectsGarbage()
    {
        QVERIFY(!catalogFromJson(""));
        QVERIFY(!catalogFromJson("{not json"));
        QVERIFY(!catalogFromJson("[1,2]"));
        QVERIFY(!catalogFromJson(R"({"version":99,"libraries":[],"books":[]})"));
        QVERIFY(!catalogFromJson(R"({"version":1,"libraries":[],"books":[{"title":"no id"}]})"));
        QVERIFY(!catalogFromJson(R"({"version":1,"libraries":"x","books":[]})"));
        CatalogState s; s.libraries = {{"l", "L", "book"}}; s.books = {bk("a", "A")};
        const QByteArray json = catalogToJson(s);
        QVERIFY(!catalogFromJson(json.left(json.size() / 2)));   // truncated
    }

    // ---- catalog persistence against the mock server
    void catalogPersistsAndColdStartsOffline()
    {
        QTemporaryDir dir; QVERIFY(dir.isValid());
        const QString file = dir.filePath("catalog.json");
        int count = 0;
        {
            MockAbs srv; AbsClient c; c.setServerUrl(srv.url()); c.setToken(QString::fromLatin1(MockAbs::kToken));
            LibraryModel books; LibraryCatalog cat(&c, &books);
            QVERIFY(!cat.setPersistPath(file));                 // nothing yet
            QSignalSpy loaded(&cat, &LibraryCatalog::itemsLoaded);
            cat.refresh();
            QTRY_COMPARE(loaded.count(), 1);
            QVERIFY(QFile::exists(file));
            count = books.totalCount();
            QVERIFY(count > 0);
        }
        QFile f(file); QVERIFY(f.open(QIODevice::ReadOnly));
        QVERIFY(!f.readAll().contains(MockAbs::kToken));         // no token on disk
        // Cold start, no server at all: the library is there before any request.
        AbsClient c2; c2.setServerUrl(QUrl("http://127.0.0.1:1")); c2.setToken("tok");
        LibraryModel books2; LibraryCatalog cat2(&c2, &books2);
        QSignalSpy restored(&cat2, &LibraryCatalog::restoredFromDisk);
        QVERIFY(cat2.setPersistPath(file));
        QCOMPARE(restored.count(), 1);
        QCOMPARE(books2.totalCount(), count);
        QVERIFY(cat2.fromCache());
        QVERIFY(!cat2.currentLibraryId().isEmpty());
        QVERIFY(books2.allBooks().first().coverUrl.toString().contains("token=tok"));   // rebuilt from the client
        // search works on the restored list
        QVERIFY(!cat2.search(books2.allBooks().first().title).isEmpty());
        // a failed refresh keeps the cached list; saving it (progress made while offline, R3P-20) keeps the same books
        cat2.refresh();
        QTRY_VERIFY(!cat2.error().isEmpty());
        QCOMPARE(books2.totalCount(), count);
        QVERIFY(cat2.fromCache());
        QVERIFY(cat2.saveNow());
        const auto after = loadCatalogFile(file);
        QVERIFY(after.has_value());
        QCOMPARE(after->books.size(), count);
    }
    void refreshReplacesTheFile()
    {
        QTemporaryDir dir; const QString file = dir.filePath("sub/catalog.json");
        CatalogState old; old.libraries = {{"lib", "Old", "book"}}; old.currentLibraryId = "lib"; old.books = {bk("old1", "Old Book")};
        QVERIFY(saveCatalogFile(file, old));
        MockAbs srv; AbsClient c; c.setServerUrl(srv.url()); c.setToken(QString::fromLatin1(MockAbs::kToken));
        LibraryModel books; LibraryCatalog cat(&c, &books);
        QVERIFY(cat.setPersistPath(file));
        QCOMPARE(books.totalCount(), 1);
        QSignalSpy loaded(&cat, &LibraryCatalog::itemsLoaded);
        cat.refresh();
        QTRY_COMPARE(loaded.count(), 1);
        QVERIFY(!cat.fromCache());
        const auto r = loadCatalogFile(file);
        QVERIFY(r);
        QCOMPARE(r->books.size(), books.totalCount());
        QVERIFY(r->books.size() > 1);
        QVERIFY(!QFile::exists(file + ".tmp"));
        QVERIFY(QDir(QFileInfo(file).absolutePath()).entryList(QDir::Files).size() == 1);   // no stray temp files
    }
    void corruptFileIsIgnored()
    {
        QTemporaryDir dir; const QString file = dir.filePath("catalog.json");
        QFile f(file); QVERIFY(f.open(QIODevice::WriteOnly)); f.write("{\"version\":1,\"libr"); f.close();
        AbsClient c; LibraryModel books; LibraryCatalog cat(&c, &books);
        QVERIFY(!cat.setPersistPath(file));
        QCOMPARE(books.totalCount(), 0);
        QVERIFY(!cat.fromCache());
        QVERIFY(cat.libraries()->rowCount() == 0);
    }
    void readOnlyCatalogNeverWrites()
    {
        QTemporaryDir dir; const QString file = dir.filePath("catalog.json");
        MockAbs srv; AbsClient c; c.setServerUrl(srv.url()); c.setToken(QString::fromLatin1(MockAbs::kToken));
        LibraryModel books; LibraryCatalog cat(&c, &books);
        cat.setPersistWritable(false);
        cat.setPersistPath(file);
        QSignalSpy loaded(&cat, &LibraryCatalog::itemsLoaded);
        cat.refresh();
        QTRY_COMPARE(loaded.count(), 1);
        QVERIFY(!QFile::exists(file));
    }
    void catalogSearchInvokable()
    {
        AbsClient c; LibraryModel books; LibraryCatalog cat(&c, &books);
        books.setBooks({bk("1", "Dune", "Frank Herbert"), bk("2", "Dune Messiah", "Frank Herbert")});
        const QVariantList r = cat.search("dune");
        QCOMPARE(r.size(), 2);
        QCOMPARE(r[0].toMap()["bookId"].toString(), QString("1"));
        QCOMPARE(r[0].toMap()["field"].toString(), QString("title"));
        QCOMPARE(cat.search("herbert", 1).size(), 1);
        QVERIFY(cat.search("").isEmpty());
    }

    // ---- browse snapshot
    static SnapshotInput sampleInput()
    {
        SnapshotInput in;
        in.generatedAt = 1700000000000;
        BookSummary a = bk("a", "The Alpha", "Ann Author", "Saga #2", "", 0.5);   a.addedAt = 10;
        BookSummary b = bk("b", "Beta", "Ann Author, Bob Writer", "Saga #1", "", 0.25); b.addedAt = 30;
        BookSummary c = bk("c", "Gamma", "Bob Writer", "", "", 1.0, true);         c.addedAt = 20;
        BookSummary e = bk("e", "Ebook", "Ann Author");                            e.hasAudio = false; e.addedAt = 99;
        in.books = {a, b, c, e};
        in.lastListened = {{"a", 500}, {"b", 900}};
        in.downloaded = {"c", "a"};
        return in;
    }
    void snapshotShape()
    {
        const Snapshot s = buildSnapshot(sampleInput());
        const auto &root = s.nodes["root"].items;
        QCOMPARE(root.size(), 4);                                       // at most the four tabs
        QCOMPARE(root[0].id, QString("tab:continue")); QCOMPARE(root[1].id, QString("tab:recent"));
        QCOMPARE(root[2].id, QString("tab:library"));  QCOMPARE(root[3].id, QString("tab:downloads"));
        auto idsOf = [&](const QString &n) { QStringList l; for (const auto &i : s.nodes[n].items) l << i.id; return l; };
        QCOMPARE(idsOf("tab:continue"), (QStringList{"book:b", "book:a"}));       // by last listened, started and unfinished only
        QCOMPARE(idsOf("tab:recent"), (QStringList{"book:b", "book:c", "book:a"})); // newest first, no ebook-only
        QCOMPARE(idsOf("tab:downloads"), (QStringList{"book:a", "book:c"}));      // by title ("The Alpha" files under A)
        QCOMPARE(idsOf("tab:library"), (QStringList{"list:series", "list:authors"}));
        QCOMPARE(idsOf("list:series"), (QStringList{"series:Saga"}));
        QCOMPARE(idsOf("series:Saga"), (QStringList{"book:b", "book:a"}));        // volume order
        QCOMPARE(idsOf("list:authors"), (QStringList{"author:Ann%20Author", "author:Bob%20Writer"}));
        QCOMPARE(idsOf("author:Bob%20Writer"), (QStringList{"book:b", "book:c"}));
        const SnapshotItem it = s.nodes["tab:continue"].items[1];                 // book a
        QCOMPARE(it.pct, 500); QCOMPARE(it.state, 1); QVERIFY(it.downloaded); QVERIFY(!it.browsable);
        const SnapshotItem fin = s.nodes["tab:downloads"].items[1];               // book c
        QCOMPARE(fin.pct, 1000); QCOMPARE(fin.state, 2);
        QCOMPARE(s.nodes["list:series"].items[0].count, 2);
    }
    void snapshotDownloadsWithoutCatalog()
    {
        // Offline start / failed sync: the catalog is empty, the downloads still list (sorted by title, "The" ignored).
        SnapshotInput in; in.generatedAt = 1;
        BookSummary z = bk("z", "Zed", "Zoe"); BookSummary t = bk("t", "The Beta", "Bo");
        in.downloaded = {"z", "t"};
        in.downloadedExtra = {z, t};
        const Snapshot s = buildSnapshot(in);
        QStringList ids; for (const auto &i : s.nodes["tab:downloads"].items) ids << i.id;
        QCOMPARE(ids, (QStringList{"book:t", "book:z"}));
        QVERIFY(s.nodes["tab:downloads"].items[0].downloaded);
        QCOMPARE(s.nodes["root"].items[3].count, 2);
        QCOMPARE(s.nodes["tab:recent"].items.size(), 0);               // catalog-only tabs stay catalog-only
    }
    void snapshotDownloadsExtraMergesWithCatalog()
    {
        SnapshotInput in = sampleInput();                              // downloaded: a ("The Alpha"), c ("Gamma")
        BookSummary dup = bk("a", "Stale Title", "Nobody");            // the catalog knows "a": it wins, no duplicate
        BookSummary m = bk("m", "Midway", "Mia");
        BookSummary notDl = bk("q", "Quiet", "Quin");                  // not in `downloaded`: ignored
        in.downloadedExtra = {dup, m, notDl};
        in.downloaded << "m";
        const Snapshot s = buildSnapshot(in);
        QStringList ids; for (const auto &i : s.nodes["tab:downloads"].items) ids << i.id;
        QCOMPARE(ids, (QStringList{"book:a", "book:c", "book:m"}));    // sorted by title across both sources
        QCOMPARE(s.nodes["tab:downloads"].items[0].title, QString("The Alpha"));
    }
    void snapshotCapsAndBuckets()
    {
        SnapshotInput in; in.generatedAt = 1;
        for (int i = 0; i < 700; ++i) {
            BookSummary b = bk(QString("id%1").arg(i), QString("Title %1").arg(i, 4, 10, QChar('0')),
                               QString("Author %1").arg(char('A' + i % 26)) + QString::number(i / 26), QString("Series %1 #1").arg(i), "", 0.1 + (i % 5) * 0.1);
            b.addedAt = i;
            in.books.push_back(b);
            in.downloaded << b.bookId;
            in.lastListened.insert(b.bookId, i);
        }
        const Snapshot s = buildSnapshot(in);
        QCOMPARE(s.nodes["tab:continue"].items.size(), kSnapshotContinueMax);
        QCOMPARE(s.nodes["tab:recent"].items.size(), kSnapshotRecentMax);
        QCOMPARE(s.nodes["tab:downloads"].items.size(), 500);
        QCOMPARE(s.nodes["tab:continue"].items[0].id, QString("book:id699"));
        QCOMPARE(s.nodes["tab:recent"].items[0].id, QString("book:id699"));
        for (auto it = s.nodes.begin(); it != s.nodes.end(); ++it) {
            const int cap = it.key() == "tab:downloads" ? 500 : kSnapshotLevelMax;
            QVERIFY2(it.value().items.size() <= cap, qPrintable(it.key()));
        }
        // 700 series: letter buckets of 100, 7 of them
        QCOMPARE(s.nodes["list:series"].items.size(), 7);
        QVERIFY(s.nodes["list:series"].items[0].id.startsWith("bucket:series:"));
        QCOMPARE(s.nodes["bucket:series:0"].items.size(), 100);
        QVERIFY(s.nodes["list:authors"].items.size() <= kSnapshotLevelMax);
    }
    void snapshotDeterministicAndRoundTrips()
    {
        const SnapshotInput in = sampleInput();
        const QByteArray j1 = snapshotToJson(buildSnapshot(in));
        SnapshotInput shuffled = in;
        std::reverse(shuffled.books.begin(), shuffled.books.end());
        std::reverse(shuffled.downloaded.begin(), shuffled.downloaded.end());
        QCOMPARE(snapshotToJson(buildSnapshot(shuffled)), j1);       // input order does not matter
        Snapshot back;
        QVERIFY(snapshotFromJson(j1, back));
        QCOMPARE(snapshotToJson(back), j1);
        QCOMPARE(back.generatedAt, in.generatedAt);
        QCOMPARE(back.nodes.size(), buildSnapshot(in).nodes.size());
        QVERIFY(!j1.contains("token"));
        QVERIFY(!j1.contains("http"));                                // ids and text only, no urls
        QVERIFY(!snapshotFromJson("{}", back));
        QVERIFY(!snapshotFromJson(R"({"version":2,"nodes":{"root":{"items":[]}}})", back));
        QVERIFY(!snapshotFromJson(j1.left(40), back));
    }
    void snapshotStructureKeyIgnoresProgressOnly()
    {
        SnapshotInput in = sampleInput();
        const Snapshot s1 = buildSnapshot(in);
        in.books[0].progress = 0.6;                                   // same state: partially played
        in.generatedAt += 5000;
        const Snapshot s2 = buildSnapshot(in);
        QVERIFY(snapshotToJson(s1) != snapshotToJson(s2));
        QCOMPARE(snapshotStructureKey(s1), snapshotStructureKey(s2));
        in.books[0].isFinished = true;                                // crosses a list boundary (leaves Continue Listening)
        QVERIFY(snapshotStructureKey(buildSnapshot(in)) != snapshotStructureKey(s1));
    }
    void snapshotFileIsAtomic()
    {
        QTemporaryDir dir; const QString p = dir.filePath("x/browse.json");
        const QByteArray j = snapshotToJson(buildSnapshot(sampleInput()));
        QVERIFY(writeSnapshotFile(p, j));
        QVERIFY(writeSnapshotFile(p, j));
        QFile f(p); QVERIFY(f.open(QIODevice::ReadOnly)); QCOMPARE(f.readAll(), j);
        QCOMPARE(QDir(dir.filePath("x")).entryList(QDir::Files).size(), 1);
    }
};

QTEST_GUILESS_MAIN(TstCatalog)
#include "tst_catalog.moc"
