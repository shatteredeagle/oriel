// SPDX-License-Identifier: MIT
// End-to-end: the real AppContext wiring (client, session, catalog, player, bookmarks, downloads, offline
// backend) against the QTcpServer mock of the server. Only the audio device is replaced (FakeOutput).
#include "app_context.h"
#include "fakes.h"
#include "mock_http.h"
#include "mock_server.h"
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace abp;

namespace {

struct MemoryStore : ITokenStore {
    QHash<QString, QString> tokens;
    void read(const QString &a, std::function<void(const QString &, const QString &)> cb) override { cb(tokens.value(a), {}); }
    void write(const QString &a, const QString &t, std::function<void(const QString &)> cb) override { tokens.insert(a, t); cb({}); }
    void remove(const QString &a, std::function<void(const QString &)> cb) override { tokens.remove(a); cb({}); }
};

// Download source that points at the file server below instead of the real item endpoint.
struct FakeSource : IDownloadSource {
    QString base;
    QVector<int> sizes{4096, 3000, 2048};
    qint64 ebookSize = 0;
    void requestPlan(const QString &id) override
    {
        QTimer::singleShot(0, this, [this, id] {
            DownloadPlan p;
            if (isEbookKey(id)) {                      // an ebook download: one epub file
                p.bookId = id;
                p.title = QStringLiteral("The Fixture Ebook");
                PlanTrack t;
                t.track.index = 1;
                t.track.url = QUrl(base + QStringLiteral("/ebook.epub"));
                t.sizeBytes = ebookSize;
                t.fileName = QStringLiteral("book.epub");
                p.tracks.append(t);
                emit planReady(p);
                return;
            }
            p.bookId = id;
            p.title = QStringLiteral("The Fixture Book");
            p.author = QStringLiteral("Ada Example");
            const double offs[] = {0, 3600.5, 6600.75}, durs[] = {3600.5, 3000.25, 1800.0};
            for (int i = 0; i < 3; ++i) {
                PlanTrack t;
                t.track.index = i + 1;
                t.track.startOffsetSec = offs[i];
                t.track.durationSec = durs[i];
                t.track.mime = QStringLiteral("audio/mpeg");
                t.track.url = QUrl(base + QStringLiteral("/f%1.mp3").arg(i + 1));
                t.sizeBytes = sizes[i];
                t.fileName = QStringLiteral("Part %1.mp3").arg(i + 1);
                p.tracks.append(t);
            }
            emit planReady(p);
        });
    }
    void authorize(QNetworkRequest &) const override {}
};

} // namespace

class TstE2e : public QObject {
    Q_OBJECT
    static constexpr const char *kBook = "li_fixture_threefile";

    QTemporaryDir dir;
    MockAbs *mock = nullptr;
    abptest::FakeOutput *out = nullptr;
    MemoryStore store;
    QSettings *sessionSettings = nullptr;
    QSettings *appSettings = nullptr;
    AppContext *app = nullptr;
    FakeSource *source = nullptr;
    qint64 now = 1000000;   // ms, the player's clock

    // Play for `ms` of wall time: the output advances, the controller's timers run.
    void playFor(qint64 ms)
    {
        for (; ms > 0; ms -= qMin<qint64>(ms, 1000)) {
            const qint64 step = qMin<qint64>(ms, 1000);
            now += step;
            out->advance(step);
            app->player()->tick();
        }
    }

    void build(bool fakeSource = false)
    {
        mock = new MockAbs(this);
        out = new abptest::FakeOutput(this);
        out->durations.insert(QUrl(), 0);   // unused; tracks have no known end in the fake
        sessionSettings = new QSettings(dir.filePath("session.ini"), QSettings::IniFormat, this);
        appSettings = new QSettings(dir.filePath("app.ini"), QSettings::IniFormat, this);
        AppOptions o;
        o.output = out;
        o.tokenStore = &store;
        o.settings = appSettings;
        o.sessionSettings = sessionSettings;
        o.downloadsDir = dir.filePath("downloads");
        o.coversDir = dir.filePath("covers");
        o.mediaSession = false;
        // Deterministic time: the test moves the clock and calls tick() itself.
        o.player.tickIntervalMs = 0;
        o.player.clock = [this] { return now; };
        if (fakeSource) {
            source = new FakeSource;
            o.downloadSource = source;
        }
        app = new AppContext(o, this);
        if (source) source->setParent(app);
    }
    void teardown()
    {
        delete app;
        app = nullptr;
        delete mock; mock = nullptr;
        delete out; out = nullptr;
        delete sessionSettings; sessionSettings = nullptr;
        delete appSettings; appSettings = nullptr;
        source = nullptr;
        store.tokens.clear();
        QDir(dir.path()).removeRecursively();
        QDir().mkpath(dir.path());
    }
    void signIn()
    {
        app->session()->login(mock->url().toString(), QStringLiteral("alice"), QString::fromLatin1(MockAbs::kPassword));
        QTRY_VERIFY2(app->session()->loggedIn(), qPrintable(app->session()->error()));
    }
    int posts(const QByteArray &prefix, const QByteArray &suffix) const
    {
        int n = 0;
        for (const auto &r : mock->seen) n += r.method == "POST" && r.path.startsWith(prefix) && r.path.endsWith(suffix);
        return n;
    }
    SeenRequest lastPost(const QByteArray &suffix) const
    {
        for (int i = mock->seen.size() - 1; i >= 0; --i)
            if (mock->seen[i].method == "POST" && mock->seen[i].path.endsWith(suffix)) return mock->seen[i];
        return {};
    }

private slots:
    void init() { QVERIFY(dir.isValid()); }
    void cleanup() { teardown(); }

    // login -> library -> play -> seek -> sync -> bookmark -> close
    void fullFlow()
    {
        build();
        auto *p = app->player();
        QVERIFY(!app->session()->loggedIn());

        signIn();
        QCOMPARE(app->session()->username(), QStringLiteral("alice"));
        QTRY_VERIFY(app->library()->totalCount() > 0);
        QTRY_VERIFY(!app->catalog()->currentLibraryId().isEmpty());
        QCOMPARE(app->session()->currentLibraryId(), app->catalog()->currentLibraryId());
        QCOMPARE(app->session()->libraries()->rowCount(), 1);
        QVERIFY(!app->session()->libraries()->roleNames().key("id") == 0);
        // The token went to the store, and never into the settings file.
        QCOMPARE(store.tokens.size(), 1);
        for (const QString &k : sessionSettings->allKeys())
            QVERIFY(!sessionSettings->value(k).toString().contains(QLatin1String(MockAbs::kToken)));

        // play: the resume point is mid-book, in the second file and the second chapter
        QCOMPARE(p->bookId(), QString());
        p->loadBook(kBook);
        QTRY_VERIFY(p->hasBook());
        QCOMPARE(p->bookId(), QString::fromLatin1(kBook));
        QCOMPARE(p->title(), QStringLiteral("The Fixture Book"));
        QCOMPARE(p->chapters()->rowCount(), 3);
        QCOMPARE(p->chapterIndex(), 1);
        QCOMPARE(p->chapterTitle(), QStringLiteral("Chapter 1"));
        QVERIFY(p->playing());
        QVERIFY(out->playing);
        QCOMPARE(p->positionSec(), 4200.5);
        QVERIFY(out->url.toString().contains(QLatin1String("/public/session/play_fixture_1/track/2")));
        QCOMPARE(out->posMs, qint64(600000));
        QCOMPARE(posts("/api/items/", "/play"), 1);

        // position advances with the (fake) clock and the chapter changes at its boundary
        playFor(2000);
        QCOMPARE(p->positionSec(), 4202.5);
        p->seek(4990);
        QCOMPARE(out->posMs, qint64((4990 - 3600.5) * 1000));
        playFor(20000);   // crosses the 15 s sync interval once
        QCOMPARE(p->chapterIndex(), 2);
        QCOMPARE(p->chapterTitle(), QStringLiteral("Chapter 2"));

        // seek -> immediate sync with the new position
        QTRY_VERIFY(posts("/api/session/play_fixture_1", "/sync") >= 2);   // seek + the 15 s tick
        const int syncs = posts("/api/session/play_fixture_1", "/sync");
        p->seek(100);
        QTRY_COMPARE(posts("/api/session/play_fixture_1", "/sync"), syncs + 1);
        QCOMPARE(lastPost("/sync").json().value("currentTime").toDouble(), 100.0);
        QCOMPARE(p->chapterIndex(), 0);
        QCOMPARE(p->positionSec(), 100.0);

        // periodic sync while playing: timeListened is wall time, not scaled by the rate
        p->setRate(2.0);
        playFor(16000);   // 16 s of wall time at 2x is 32 s of book; the sync at 15 s reports 15 s listened
        QTRY_VERIFY(posts("/api/session/play_fixture_1", "/sync") >= syncs + 2);
        const QJsonObject periodic = lastPost("/sync").json();
        QCOMPARE(periodic.value("timeListened").toDouble(), 15.0);
        QCOMPARE(periodic.value("currentTime").toDouble(), 130.0);
        QCOMPARE(periodic.value("duration").toDouble(), 8400.75);

        // pause syncs once; a paused player does not keep syncing
        p->pause();
        QVERIFY(!p->playing());
        QTRY_VERIFY(lastPost("/sync").json().value("currentTime").toDouble() == 132.0);
        QCOMPARE(lastPost("/sync").json().value("timeListened").toDouble(), 1.0);
        const int afterPause = posts("/api/session/play_fixture_1", "/sync");
        playFor(20000);
        QTest::qWait(100);
        QCOMPARE(posts("/api/session/play_fixture_1", "/sync"), afterPause);
        p->play();

        // speed is remembered
        p->setRate(1.5);
        QCOMPARE(out->rate, 1.5);
        QCOMPARE(appSettings->value("player/rate").toDouble(), 1.5);

        // bookmarks through the client
        QVERIFY(p->bookmarks() != nullptr);
        p->seek(2000);
        p->addBookmark();
        QTRY_COMPARE(p->bookmarks()->rowCount(), 1);
        const QString title = p->bookmarks()->index(0, 0).data(Qt::DisplayRole).toString();
        QVERIFY2(title.startsWith(QLatin1String("Chapter 1, 33:20")), qPrintable(title));
        QCOMPARE(mock->count("POST", "/api/me/item/li_fixture_threefile/bookmark"), 1);
        p->renameBookmark(0, QStringLiteral("The good part"));
        QTRY_COMPARE(p->bookmarks()->index(0, 0).data(Qt::DisplayRole).toString(), QStringLiteral("The good part"));
        p->removeBookmark(0);
        QTRY_COMPARE(p->bookmarks()->rowCount(), 0);

        // close: final sync carries the position, the session is closed exactly once, state resets
        p->seek(2400);
        p->stop();
        QVERIFY(!p->hasBook());
        QCOMPARE(p->bookId(), QString());
        QCOMPARE(p->bookmarks()->rowCount(), 0);
        QTRY_COMPARE(posts("/api/session/play_fixture_1", "/close"), 1);
        QCOMPARE(lastPost("/close").json().value("currentTime").toDouble(), 2400.0);
        QVERIFY(!out->playing);
    }

    // quitting while a book plays must still deliver the final sync and the close
    void quitFlushesClose()
    {
        build();
        signIn();
        app->player()->loadBook(kBook);
        QTRY_VERIFY(app->player()->hasBook());
        playFor(3000);
        app->shutdown();
        QCOMPARE(posts("/api/session/play_fixture_1", "/close"), 1);
        QCOMPARE(lastPost("/close").json().value("timeListened").toDouble(), 3.0);
    }

    // sign-in survives a restart through the token store (the keychain in production)
    void restoreFromKeychain()
    {
        build();
        signIn();
        QTRY_VERIFY(app->library()->totalCount() > 0);
        const QUrl url = mock->url();
        delete app;
        app = nullptr;
        out->deleteLater();
        out = new abptest::FakeOutput(this);
        AppOptions o;
        o.output = out;
        o.tokenStore = &store;
        o.settings = appSettings;
        o.sessionSettings = sessionSettings;
        o.downloadsDir = dir.filePath("downloads");
        o.coversDir = dir.filePath("covers");
        o.mediaSession = false;
        app = new AppContext(o, this);
        app->session()->restore();
        QCOMPARE(app->session()->serverUrl(), url.toString());
        QTRY_VERIFY(app->session()->loggedIn());
        QTRY_VERIFY(app->library()->totalCount() > 0);
        app->session()->logout();
        QVERIFY(!app->session()->loggedIn());
        QCOMPARE(app->library()->totalCount(), 0);
        QVERIFY(store.tokens.isEmpty());
    }

    void multiLibraryAndSort()
    {
        build();
        mock->multiLib = true;
        signIn();
        QTRY_VERIFY(app->library()->totalCount() > 0);
        QTRY_VERIFY(app->session()->libraries()->rowCount() >= 2);
        // "All libraries" publishes each library as it arrives: under load the first count was the first library alone,
        // the same number the selection below then showed.
        QTRY_VERIFY(!app->library()->loading());
        const int first = app->library()->totalCount();
        const QString other = app->session()->libraries()->index(1, 0).data(Qt::UserRole + 1).toString();
        app->session()->selectLibrary(other);
        QTRY_COMPARE(app->session()->currentLibraryId(), other);
        QTRY_VERIFY(app->library()->totalCount() > 0 && app->library()->totalCount() != first);
        QCOMPARE(appSettings->value("library/id").toString(), other);   // remembered for the next start
        app->library()->setSortKey(LibraryModel::SortAuthor);
        QCOMPARE(app->library()->sortKey(), LibraryModel::SortAuthor);
    }

    // download a book, then play it with the server up (files swapped in) and down (offline session)
    void downloadAndOfflinePlayback()
    {
        build(true);
        MockHttp files;
        source->base = files.base();
        for (int i = 0; i < 3; ++i)
            files.routes.insert(QByteArray("/f%1.mp3").replace("%1", QByteArray::number(i + 1)),
                                MockHttp::Route{MockHttp::pattern(source->sizes[i], i + 1)});
        signIn();
        auto *d = app->downloads();
        auto *p = app->player();
        QCOMPARE(d->stateOf(kBook), QString());
        d->download(kBook);
        QTRY_COMPARE_WITH_TIMEOUT(d->stateOf(kBook), QStringLiteral("done"), 10000);
        QCOMPARE(d->count(), 1);
        QCOMPARE(d->model()->rowCount(), 1);
        QCOMPARE(d->totalBytes(), double(4096 + 3000 + 2048));
        QCOMPARE(d->activeCount(), 0);
        const auto names = d->model()->roleNames();
        const QModelIndex row = d->model()->index(0, 0);
        QCOMPARE(d->model()->data(row, names.key("status")).toString(), QStringLiteral("done"));
        QCOMPARE(d->model()->data(row, names.key("progress")).toDouble(), 1.0);
        QCOMPARE(d->model()->data(row, names.key("bookId")).toString(), QString::fromLatin1(kBook));

        // server up: a normal session, but the audio comes from disk
        p->loadBook(kBook);
        QTRY_VERIFY(p->hasBook());
        QVERIFY2(out->url.isLocalFile(), qPrintable(out->url.toString()));
        QCOMPARE(p->positionSec(), 4200.5);   // the server still owns the position
        QCOMPARE(p->chapters()->rowCount(), 3);
        p->seek(300);
        p->stop();
        QTRY_COMPARE(posts("/api/session/play_fixture_1", "/close"), 1);

        // server down: still plays, chapters from the cache, nothing is sent to the server
        mock->forceStatus = 503;
        const int seenBefore = mock->seen.size();
        p->loadBook(kBook);
        QTRY_VERIFY(p->hasBook());
        QVERIFY(out->url.isLocalFile());
        QCOMPARE(p->chapters()->rowCount(), 3);
        QCOMPARE(p->positionSec(), 300.0);   // where the online session was closed (the close is written to the queue first, R3P-7)
        QVERIFY(p->error().isEmpty());
        p->seek(5000);
        QCOMPARE(p->chapterIndex(), 2);
        p->stop();
        QTest::qWait(100);
        for (int i = seenBefore; i < mock->seen.size(); ++i)
            QVERIFY2(!mock->seen[i].path.contains("/session/"), mock->seen[i].path.constData());

        // the offline position is remembered locally
        p->loadBook(kBook);
        QTRY_VERIFY(p->hasBook());
        QCOMPARE(p->positionSec(), 5000.0);
        p->stop();

        // a book that was never downloaded still fails honestly
        p->loadBook("not-downloaded");
        QTRY_VERIFY(!p->error().isEmpty());
        QVERIFY(!p->hasBook());

        d->remove(kBook);
        QCOMPARE(d->count(), 0);
        QCOMPARE(d->stateOf(kBook), QString());
    }

    // A1a: a book listened to offline is queued on disk, survives a restart, and the position and the listening time
    // reach the server when it is back (POST /api/session/local, then PATCH), without anyone pressing anything.
    void offlineListeningUploadsOnReconnect()
    {
        build(true);
        MockHttp files;
        source->base = files.base();
        for (int i = 0; i < 3; ++i)
            files.routes.insert(QByteArray("/f%1.mp3").replace("%1", QByteArray::number(i + 1)),
                                MockHttp::Route{MockHttp::pattern(source->sizes[i], i + 1)});
        signIn();
        app->downloads()->download(kBook);
        QTRY_COMPARE_WITH_TIMEOUT(app->downloads()->stateOf(kBook), QStringLiteral("done"), 10000);
        auto *p = app->player();
        mock->autoLastUpdate = true;
        mock->ebookProgress = QJsonObject{{"id", "p1"}, {"currentTime", 100.0}, {"lastUpdate", 5000.0}};

        mock->forceStatus = 503;                              // offline from here
        p->loadBook(kBook);
        QTRY_VERIFY(p->hasBook());
        p->seek(5000);
        playFor(20000);                                       // 20 s of listening
        p->stop();
        QTest::qWait(100);
        const QString queue = dir.filePath("downloads/audio-positions.json");
        QVERIFY(QFileInfo::exists(queue));                    // durable already, before any upload
        QCOMPARE(mock->localSessions.size(), 0);

        // "restart": a new app on the same data, still offline, resumes where the queue says
        QVERIFY(QFile::copy(queue, queue + ".keep"));
        delete app; app = nullptr;
        delete out; out = new abptest::FakeOutput(this);
        AppOptions o;
        o.output = out; o.tokenStore = &store; o.settings = appSettings; o.sessionSettings = sessionSettings;
        o.downloadsDir = dir.filePath("downloads"); o.coversDir = dir.filePath("covers"); o.mediaSession = false;
        o.player.tickIntervalMs = 0; o.player.clock = [this] { return now; };
        source = new FakeSource; o.downloadSource = source;
        app = new AppContext(o, this);
        source->setParent(app);
        mock->forceStatus = 0;
        app->session()->restore();                            // signing back in is what triggers the upload
        QTRY_VERIFY(app->session()->loggedIn());
        QTRY_COMPARE_WITH_TIMEOUT(mock->localSessions.size(), 1, 8000);
        QTRY_COMPARE(mock->ebookProgress.value("currentTime").toDouble(), 5020.0);
        const QJsonObject ls = mock->localSessions.first().toObject();
        QVERIFY(ls.value("timeListening").toDouble() >= 19.0 && ls.value("timeListening").toDouble() <= 21.0);
        QCOMPARE(ls.value("libraryItemId").toString(), QString::fromLatin1(kBook));
        QTRY_VERIFY(mock->count("PATCH", "/api/me/progress/") >= 1);
        QTest::qWait(100);
        const int sessions = mock->localSessions.size();
        app->client()->fetchMe();                             // another trigger: nothing is sent twice
        QTest::qWait(300);
        QCOMPARE(mock->localSessions.size(), sessions);
    }

    // An ebook is downloaded, read from disk with the server down, and the position is uploaded later
    // unless another device has read on in the meantime.
    void offlineEbookReading()
    {
        QFile ef(QStringLiteral(ABP_EPUB_FIXTURE));
        QVERIFY(ef.open(QIODevice::ReadOnly));
        const QByteArray epub = ef.readAll();
        build(true);
        MockHttp files;
        source->base = files.base();
        source->ebookSize = epub.size();
        files.routes.insert("/ebook.epub", MockHttp::Route{epub});
        signIn();
        auto *d = app->downloads();
        auto *r = app->reader();
        r->setViewport(260, 120, 1);

        const QString key = d->ebookKey("e1");
        QCOMPARE(key, QStringLiteral("ebook:e1"));
        d->download(key);
        QTRY_COMPARE_WITH_TIMEOUT(d->stateOf(key), QStringLiteral("done"), 10000);
        QCOMPARE(d->stateOf("e1"), QString());                      // the audio of the item is untouched
        const auto names = d->model()->roleNames();
        const QModelIndex row = d->model()->index(0, 0);
        QCOMPARE(d->model()->data(row, names.key("isEbook")).toBool(), true);
        QCOMPARE(d->model()->data(row, names.key("itemId")).toString(), QStringLiteral("e1"));
        QCOMPARE(d->model()->data(row, names.key("bookId")).toString(), key);
        QVERIFY(!app->downloadManager()->ebookPath("e1").isEmpty());

        // online, from disk: the file is not fetched again, the server's saved position is asked for
        mock->ebookProgress = QJsonObject{{"id", "p1"}, {"ebookLocation", "epubcfi(/6/4!/4/1:0)"}, {"ebookProgress", 0.2}, {"lastUpdate", 1000.0}};
        const int fetchesBefore = mock->count("GET", "/api/items/e1/ebook");
        r->openEbookItem("e1", "epub");
        QTRY_VERIFY(r->isOpen());
        QCOMPARE(mock->count("GET", "/api/items/e1/ebook"), fetchesBefore);
        QVERIFY(mock->count("GET", "/api/me/progress/e1") >= 1);
        r->closeReader();
        r->probe("another-book");                                   // put the book away

        // server unreachable: still opens, position survives locally, nothing lost
        mock->forceStatus = 503;
        r->openEbookItem("e1", "epub");
        QTRY_VERIFY(r->isOpen());
        r->nextPage(); r->nextPage();
        r->closeReader();
        auto *pos = app->ebookPositions();
        QTRY_COMPARE(pos->dirtyIds(), QStringList{"e1"});
        const QString offlineCfi = pos->get("e1").cfi;
        QVERIFY(offlineCfi.startsWith("epubcfi("));
        r->probe("another-book");
        r->openEbookItem("e1", "epub");                             // restart-like: reopens at the local position
        QTRY_VERIFY(r->isOpen());
        r->closeReader();
        QCOMPARE(pos->get("e1").cfi, offlineCfi);
        r->probe("another-book");

        QTest::qWait(300);                                          // let the offline attempts finish arriving
        // back online, but another device has read on since: its position is kept, ours is not uploaded
        mock->forceStatus = 0;
        mock->ebookProgress = QJsonObject{{"id", "p1"}, {"ebookLocation", "epubcfi(/6/2!/4/1:0)"}, {"ebookProgress", 0.9},
                                          {"lastUpdate", double(QDateTime::currentMSecsSinceEpoch() + 60000)}};
        const int patchesBefore = mock->count("PATCH", "/api/me/progress/e1");
        app->syncPendingEbookPositions();
        QTRY_COMPARE(pos->dirtyIds().size(), 0);
        QCOMPARE(mock->count("PATCH", "/api/me/progress/e1"), patchesBefore);
        QCOMPARE(mock->ebookProgress.value("ebookLocation").toString(), QStringLiteral("epubcfi(/6/2!/4/1:0)"));
        QCOMPARE(pos->get("e1").cfi, QStringLiteral("epubcfi(/6/2!/4/1:0)"));

        // read offline again, nobody else moved: the position is uploaded when the server is back
        mock->forceStatus = 503;
        r->openEbookItem("e1", "epub");
        QTRY_VERIFY(r->isOpen());
        r->nextPage(); r->nextPage(); r->nextPage();
        r->closeReader();
        QTRY_COMPARE(pos->dirtyIds(), QStringList{"e1"});
        const QString laterCfi = pos->get("e1").cfi;
        QTest::qWait(300);
        mock->forceStatus = 0;
        mock->ebookProgress = QJsonObject{{"id", "p1"}, {"ebookLocation", "epubcfi(/6/2!/4/1:0)"}, {"ebookProgress", 0.9}, {"lastUpdate", 1000.0}};
        app->syncPendingEbookPositions();
        QTRY_COMPARE(pos->dirtyIds().size(), 0);
        QCOMPARE(mock->ebookProgress.value("ebookLocation").toString(), laterCfi);

        d->remove(key);
        QVERIFY(app->downloadManager()->ebookPath("e1").isEmpty());
    }
};

QTEST_MAIN(TstE2e)
#include "tst_e2e.moc"
