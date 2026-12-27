// SPDX-License-Identifier: MIT
// OrielCore on a plain QCoreApplication: no QGuiApplication, no QML, no display. Covers construction, sign-in and
// catalog load, the cold-start path (catalog and browse snapshot from disk before any network), and the single-writer rule.
#include "browse_snapshot.h"
#include "fakes.h"
#include "mock_http.h"
#include "mock_server.h"
#include "oriel_core.h"
#include "single_instance.h"
#include <QCoreApplication>
#include <QLocalServer>
#include <thread>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QElapsedTimer>
#include <QtTest>

using namespace abp;

namespace {
struct MemoryStore : ITokenStore {
    QHash<QString, QString> tokens;
    void read(const QString &a, std::function<void(const QString &, const QString &)> cb) override { cb(tokens.value(a), {}); }
    void write(const QString &a, const QString &t, std::function<void(const QString &)> cb) override { tokens.insert(a, t); cb({}); }
    void remove(const QString &a, std::function<void(const QString &)> cb) override { tokens.remove(a); cb({}); }
};

class OneFileSource : public IDownloadSource {
public:
    DownloadPlan plan;
    void requestPlan(const QString &id) override { QTimer::singleShot(0, this, [this, id] { if (id == plan.bookId) emit planReady(plan); else emit planFailed(id, "no"); }); }
    void authorize(QNetworkRequest &) const override {}
};
} // namespace

class TstCore : public QObject {
    Q_OBJECT
    QTemporaryDir dir;
    MemoryStore store;

    CoreOptions options(abptest::FakeOutput *out, const QString &tag, QSettings *&settings, QSettings *&sessionSettings)
    {
        settings = new QSettings(dir.filePath(tag + "-app.ini"), QSettings::IniFormat, this);
        sessionSettings = new QSettings(dir.filePath(tag + "-session.ini"), QSettings::IniFormat, this);
        CoreOptions o;
        o.output = out;
        o.tokenStore = &store;
        o.settings = settings;
        o.sessionSettings = sessionSettings;
        o.downloadsDir = dir.filePath("data");
        o.coversDir = dir.filePath("covers");
        o.mediaSession = false;
        o.browseSnapshot = true;
        o.player.tickIntervalMs = 0;
        return o;
    }
    static QString readFile(const QString &p) { QFile f(p); return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString(); }

private slots:
    void init() { QVERIFY(dir.isValid()); }
    void cleanup() { QDir(dir.path()).removeRecursively(); QDir().mkpath(dir.path()); store.tokens.clear(); }

    void runsWithoutAnyGui()
    {
        QVERIFY(QCoreApplication::instance() != nullptr);
        QVERIFY(QCoreApplication::instance()->metaObject()->className() == QByteArray("QCoreApplication"));   // not QGuiApplication
        MockAbs mock;
        abptest::FakeOutput out;
        QSettings *s, *ss;
        OrielCore core(options(&out, "a", s, ss));
        QVERIFY(core.isWriter());
        QVERIFY(core.player() && core.client() && core.catalog() && core.downloads() && core.ebookPositions());
        QVERIFY(!core.session()->loggedIn());
        core.session()->login(mock.url().toString(), "alice", QString::fromLatin1(MockAbs::kPassword));
        QTRY_VERIFY2(core.session()->loggedIn(), qPrintable(core.session()->error()));
        QTRY_VERIFY(core.library()->totalCount() > 0);
        QCOMPARE(core.authToken(), core.client()->token());
        QVERIFY(!core.authToken().isEmpty());
        // the persisted catalog and the browse snapshot appear next to the downloads
        QTRY_VERIFY(QFile::exists(core.catalogPath()));
        QTRY_VERIFY(QFile::exists(core.snapshotPath()));
        Snapshot snap;
        QVERIFY(snapshotFromJson(readFile(core.snapshotPath()).toUtf8(), snap));
        QCOMPARE(snap.nodes["root"].items.size(), 4);
        QVERIFY(!snap.nodes["tab:recent"].items.isEmpty());
        QVERIFY(!readFile(core.catalogPath()).contains(QString::fromLatin1(MockAbs::kToken)));
        QVERIFY(!readFile(core.snapshotPath()).contains(QString::fromLatin1(MockAbs::kToken)));
        // QML-free search over the live catalog
        const QString first = core.library()->allBooks().first().title;
        QVERIFY(!core.catalog()->search(first).isEmpty());
    }

    // The car's Downloads tab: the snapshot is rewritten when a download finishes and when it is removed (the Java side
    // watches browse.json and notifies the open lists).
    void snapshotFollowsDownloadsCompleteAndRemove()
    {
        MockAbs mock;
        MockHttp http;
        const QByteArray body = MockHttp::pattern(50 * 1024, 5);
        abptest::FakeOutput out;
        QSettings *s, *ss;
        OneFileSource src;
        CoreOptions o = options(&out, "dl", s, ss);
        o.downloadSource = &src;
        OrielCore core(o);
        core.session()->login(mock.url().toString(), "alice", QString::fromLatin1(MockAbs::kPassword));
        QTRY_VERIFY(core.library()->totalCount() > 0);
        QTRY_VERIFY(QFile::exists(core.snapshotPath()));
        const QString id = core.library()->allBooks().first().bookId;
        http.routes["/f.mp3"].body = body;
        src.plan.bookId = id; src.plan.title = "T"; src.plan.author = "A";
        PlanTrack t;
        t.track.index = 1; t.track.durationSec = 10; t.track.mime = "audio/mpeg";
        t.track.url = QUrl(http.base() + "/f.mp3"); t.sizeBytes = body.size(); t.fileName = "f.mp3";
        src.plan.tracks.push_back(t);
        auto downloadsNode = [&] {
            Snapshot snap;
            if (!snapshotFromJson(readFile(core.snapshotPath()).toUtf8(), snap)) return QStringList{"<unreadable>"};
            QStringList ids;
            for (const SnapshotItem &i : snap.nodes["tab:downloads"].items) ids << i.id;
            return ids;
        };
        QVERIFY(!downloadsNode().contains("book:" + id));
        core.downloads()->download(id);
        QTRY_VERIFY2_WITH_TIMEOUT(core.downloads()->stateOf(id) == "done", "download", 10000);
        QTRY_VERIFY_WITH_TIMEOUT(downloadsNode().contains("book:" + id), 10000);
        core.downloads()->remove(id);
        QTRY_VERIFY_WITH_TIMEOUT(!downloadsNode().contains("book:" + id), 10000);
    }

    void coldStartServesCatalogAndSnapshotBeforeTheNetwork()
    {
        int total = 0;
        {
            MockAbs mock;
            abptest::FakeOutput out;
            QSettings *s, *ss;
            OrielCore core(options(&out, "a", s, ss));
            core.session()->login(mock.url().toString(), "alice", QString::fromLatin1(MockAbs::kPassword));
            QTRY_VERIFY(core.library()->totalCount() > 0);
            QTRY_VERIFY(QFile::exists(core.catalogPath()));
            total = core.library()->totalCount();
            core.shutdown();
            QVERIFY(QFile::exists(core.snapshotPath()));
        }
        abptest::FakeOutput out;
        QSettings *s, *ss;
        OrielCore cold(options(&out, "a", s, ss));          // same account (its settings), not signed in yet, no server reachable
        QCOMPARE(cold.library()->totalCount(), total);       // served from disk, nothing asked of the network
        QVERIFY(cold.catalog()->fromCache());
        QVERIFY(!cold.session()->loggedIn());
        QVERIFY(!cold.catalog()->search(cold.library()->allBooks().first().title).isEmpty());
        // a signed-out core must not wipe the good snapshot
        cold.writeBrowseSnapshot();
        Snapshot snap;
        QVERIFY(snapshotFromJson(readFile(cold.snapshotPath()).toUtf8(), snap));
        QVERIFY(!snap.nodes["tab:recent"].items.isEmpty());
    }

    // A library restored from disk before the session knows the server had relative cover urls ("/api/items/x/cover"): QML
    // resolved them against its own file (qrc:/api/items/...). No url until the address is known, real ones at sign-in.
    void restoredLibraryNeverHasRelativeCoverUrls()
    {
        MockAbs mock;
        {
            abptest::FakeOutput out;
            QSettings *s, *ss;
            OrielCore core(options(&out, "a", s, ss));
            core.session()->login(mock.url().toString(), "alice", QString::fromLatin1(MockAbs::kPassword));
            QTRY_VERIFY(core.library()->totalCount() > 0);
            QTRY_VERIFY(QFile::exists(core.catalogPath()));
            core.shutdown();
        }
        abptest::FakeOutput out;
        QSettings *s, *ss;
        OrielCore cold(options(&out, "a", s, ss));
        QVERIFY(cold.library()->totalCount() > 0);
        for (const BookSummary &b : cold.library()->allBooks())
            QVERIFY2(b.coverUrl.isEmpty() || !b.coverUrl.isRelative(), qPrintable(b.coverUrl.toString()));
        // At the moment the session is signed in (before the library reload has answered) every cover is a server url.
        bool checked = false, allAbsolute = true;
        connect(cold.session(), &Session::changed, this, [&] {
            if (checked || !cold.session()->loggedIn()) return;
            checked = true;
            for (const BookSummary &b : cold.library()->allBooks())
                allAbsolute = allAbsolute && b.coverUrl.host() == mock.url().host() && b.coverUrl.port() == mock.url().port();
        });
        cold.session()->restore();
        QTRY_VERIFY(checked);
        QVERIFY(allAbsolute);
    }

    // One failed items request (the server or a connection hiccup at start-up) must not leave an empty library: the catalog
    // tries again by itself. Before, Home stayed on "Your library is empty" until the user pulled to refresh.
    void libraryLoadRetriesAfterATransientFailure()
    {
        MockAbs mock;
        mock.failOnce.insert("/api/libraries/", 501);   // the items request only
        abptest::FakeOutput out;
        QSettings *s, *ss;
        OrielCore core(options(&out, "a", s, ss));
        core.session()->login(mock.url().toString(), "alice", QString::fromLatin1(MockAbs::kPassword));
        QTRY_VERIFY(core.session()->loggedIn());
        QTRY_VERIFY_WITH_TIMEOUT(core.library()->totalCount() > 0, 10000);   // default first retry after 2 s
        QVERIFY(core.catalog()->error().isEmpty());
        QVERIFY(!core.catalog()->loading());
        QCOMPARE(mock.count("GET", "/api/libraries/"), 2);
    }

    // A refused token is not retried (the session handles it), and the retries stop after the last delay.
    void libraryLoadRetriesAreBounded()
    {
        MockAbs mock;
        abptest::FakeOutput out;
        QSettings *s, *ss;
        OrielCore core(options(&out, "a", s, ss));
        core.catalog()->setRetryDelays({20, 20});
        core.session()->login(mock.url().toString(), "alice", QString::fromLatin1(MockAbs::kPassword));
        QTRY_VERIFY(core.library()->totalCount() > 0);
        const int before = mock.count("GET", "/api/libraries");
        mock.forceStatus = 503;
        core.catalog()->refresh();
        QTRY_VERIFY(!core.catalog()->loading() && !core.catalog()->retryPending() && mock.count("GET", "/api/libraries") >= before + 3);
        QTest::qWait(150);
        QCOMPARE(mock.count("GET", "/api/libraries"), before + 3);   // the refresh and 2 retries
        QVERIFY(!core.catalog()->error().isEmpty());
        mock.forceStatus = 401;
        core.catalog()->refresh();
        QTRY_VERIFY(!core.catalog()->loading());
        QTest::qWait(150);
        QVERIFY(!core.catalog()->retryPending());
        QCOMPARE(mock.count("GET", "/api/libraries"), before + 4);
    }

    void corruptCatalogFileStartsEmpty()
    {
        QDir().mkpath(dir.filePath("data"));
        QFile f(dir.filePath("data/catalog.json")); QVERIFY(f.open(QIODevice::WriteOnly)); f.write("garbage{"); f.close();
        abptest::FakeOutput out;
        QSettings *s, *ss;
        OrielCore core(options(&out, "a", s, ss));
        QCOMPARE(core.library()->totalCount(), 0);
        QVERIFY(!core.catalog()->fromCache());
    }

    // ---- single writer
    void onlyOneCorePerDataDirIsTheWriter()
    {
        MockAbs mock;
        abptest::FakeOutput out1, out2;
        QSettings *s1, *ss1, *s2, *ss2;
        CoreOptions o1 = options(&out1, "w", s1, ss1);
        o1.writerMode = CoreOptions::WriterMode::Enforce;
        auto writer = std::make_unique<OrielCore>(o1);
        QVERIFY(writer->isWriter());
        writer->session()->login(mock.url().toString(), "alice", QString::fromLatin1(MockAbs::kPassword));
        QTRY_VERIFY(writer->library()->totalCount() > 0);
        QTRY_VERIFY(QFile::exists(writer->catalogPath()));
        const QString catalogBefore = readFile(writer->catalogPath());
        QFile::remove(writer->snapshotPath());

        CoreOptions o2 = options(&out2, "r", s2, ss2);
        o2.writerMode = CoreOptions::WriterMode::Enforce;
        auto reader = std::make_unique<OrielCore>(o2);       // the "UI process"
        QVERIFY(!reader->isWriter());
        QVERIFY(reader->authToken().isEmpty());               // auth is held by the writer
        QVERIFY(!reader->mayWrite("test"));
        QVERIFY(reader->library()->totalCount() > 0);         // still reads the persisted catalog
        QVERIFY(!reader->catalog()->saveNow());
        QVERIFY(!reader->writeBrowseSnapshot());
        QVERIFY(!QFile::exists(reader->snapshotPath()));
        QCOMPARE(readFile(writer->catalogPath()), catalogBefore);
        // audio progress cannot leave a read-only core: starting a session is refused before it reaches the server
        const int plays = mock.count("POST", "/api/items/");
        reader->player()->loadBook("li_fixture_threefile");
        QTRY_VERIFY(!reader->player()->error().isEmpty());
        QVERIFY(!reader->player()->hasBook());
        QCOMPARE(mock.count("POST", "/api/items/"), plays);
        QCOMPARE(mock.count("POST", "/api/session/"), 0);

        // the lock goes with the writer: the next core becomes the writer
        reader.reset();
        writer.reset();
        abptest::FakeOutput out3;
        QSettings *s3, *ss3;
        CoreOptions o3 = options(&out3, "n", s3, ss3);
        o3.writerMode = CoreOptions::WriterMode::Enforce;
        OrielCore next(o3);
        QVERIFY(next.isWriter());
    }

    // C2: the writer lock must not expire while its owner lives (QLockFile's default 30 s stale time would hand it to a second process)
    void aLongHeldWriterLockIsNotTakenOver()
    {
        abptest::FakeOutput out1, out2;
        QSettings *s1, *ss1, *s2, *ss2;
        CoreOptions o1 = options(&out1, "w", s1, ss1);
        o1.writerMode = CoreOptions::WriterMode::Enforce;
        OrielCore writer(o1);
        QVERIFY(writer.isWriter());
        // Qt checks the owner's PID first, and inside one process (also with the file rewritten to name another host, tried) a live
        // owner is never taken over whatever the stale time, so no behaviour check here can tell 0 from 30 s. The fix itself is
        // therefore asserted directly: this check fails if setStaleLockTime(0) is removed or changed.
        QCOMPARE(writer.writerLockStaleTimeMs(), 0);
        QFile lockFile(QDir(writer.dataDir()).filePath("writer.lock"));
        QVERIFY(lockFile.exists());
#ifndef Q_OS_WIN
        // Windows: QLockFile keeps the file open with FILE_SHARE_READ only, so a second handle with write access (needed to
        // set the file time) is refused with a sharing violation. The age cannot be faked there; the second core below must
        // still not take the lock of a live writer.
        QVERIFY(lockFile.open(QIODevice::ReadWrite));
        QVERIFY(lockFile.setFileTime(QDateTime::currentDateTime().addSecs(-60), QFileDevice::FileModificationTime));
        lockFile.close();
#endif
        CoreOptions o2 = options(&out2, "r", s2, ss2);
        o2.writerMode = CoreOptions::WriterMode::Enforce;
        OrielCore second(o2);
        QVERIFY2(!second.isWriter(), "a second process took the lock of a live writer");
        QVERIFY(second.authToken().isEmpty());
    }

    void aSecondDesktopLaunchRaisesTheFirstAndStops()
    {
        const QString d = dir.filePath("inst");
        SingleInstance first(d, "oriel-test");
        QVERIFY(first.acquire());
        QSignalSpy raised(&first, &SingleInstance::raiseRequested);
        SingleInstance second(d, "oriel-test");
        QVERIFY(!second.acquire());              // told to exit ...
        QTRY_VERIFY(raised.count() >= 1);        // ... after asking the first one to come to the front
        SingleInstance other(dir.filePath("inst2"), "oriel-test");   // another data directory is independent
        QVERIFY(other.acquire());
    }

    void aSecondLaunchPassesItsActivationTokenAndHearsTheAnswer()
    {
        // R2-26: the launcher's XDG activation token reaches the first instance, which answers so the second can tell
        const QString d = dir.filePath("inst-token");
        qputenv("XDG_ACTIVATION_TOKEN", "tok-123_abc");
        SingleInstance first(d, "oriel-test-tok");
        QVERIFY(first.acquire());
        QSignalSpy raised(&first, &SingleInstance::raiseRequested);
        SingleInstance::Outcome out = SingleInstance::Outcome::NoAnswer;
        std::thread t([&] {                       // the second process; this thread keeps the first one's event loop running
            SingleInstance second(d, "oriel-test-tok");
            out = second.tryAcquire(true, 3000);
        });
        QTRY_VERIFY_WITH_TIMEOUT(raised.count() >= 1, 5000);
        t.join();
        qunsetenv("XDG_ACTIVATION_TOKEN");
        QCOMPARE(raised.first().at(0).toString(), QString("tok-123_abc"));
        QVERIFY(out == SingleInstance::Outcome::Raised);
    }

    void aReplacementStartedByTheUpdaterWaitsForTheOldInstanceToLetGo()
    {
        const QString d = dir.filePath("inst-restart");
        auto old = std::make_unique<SingleInstance>(d, "oriel-test-restart");
        QVERIFY(old->acquire());
        SingleInstance::Outcome plain = SingleInstance::Outcome::Owner, waited = SingleInstance::Outcome::Raised;
        qint64 waitedMs = 0;
        std::thread t([&] {
            SingleInstance quick(d, "oriel-test-restart");
            plain = quick.tryAcquire(false);                       // the old behaviour: refused at once, so both would exit
            SingleInstance repl(d, "oriel-test-restart");
            QElapsedTimer el; el.start();
            waited = repl.tryAcquireWaiting(5000, 50, 300);        // the replacement: the old one closes 400 ms from now
            waitedMs = el.elapsed();
        });
        QTest::qWait(400);
        old.reset();                                               // the old process exits and drops the lock
        t.join();
        QVERIFY(plain != SingleInstance::Outcome::Owner);
        QVERIFY(waited == SingleInstance::Outcome::Owner);
        QVERIFY2(waitedMs >= 300 && waitedMs < 4000, qPrintable(QString::number(waitedMs)));
        // and an old instance that never lets go is still reported, after the bounded wait
        SingleInstance stuck(dir.filePath("inst-stuck"), "oriel-test-stuck");
        QVERIFY(stuck.acquire());
        SingleInstance::Outcome o = SingleInstance::Outcome::Owner;
        std::thread t2([&] { SingleInstance r(dir.filePath("inst-stuck"), "oriel-test-stuck"); o = r.tryAcquireWaiting(300, 50, 100); });
        QTest::qWait(1500);
        t2.join();
        QVERIFY(o != SingleInstance::Outcome::Owner);
    }

    void aHolderThatNeverAnswersIsReportedNotSilentlyIgnored()
    {
        const QString d = dir.filePath("inst-silent");
        SingleInstance first(d, "oriel-test-silent");
        QVERIFY(first.acquire());
        QLocalServer::removeServer(first.serverName());         // swap the real listener for one that never answers
        QLocalServer mute;
        QVERIFY(mute.listen(first.serverName()));
        SingleInstance::Outcome out = SingleInstance::Outcome::Raised;
        std::thread t([&] {
            SingleInstance second(d, "oriel-test-silent");
            out = second.tryAcquire(true, 300);
        });
        QTRY_VERIFY_WITH_TIMEOUT(mute.hasPendingConnections(), 3000);
        t.join();
        QVERIFY(out == SingleInstance::Outcome::NoAnswer);
    }

    void desktopDefaultIsAlwaysTheWriter()
    {
        abptest::FakeOutput out1, out2;
        QSettings *s1, *ss1, *s2, *ss2;
        OrielCore a(options(&out1, "a", s1, ss1));
        OrielCore b(options(&out2, "b", s2, ss2));            // WriterMode::Always: no cross-process lock, as before
        QVERIFY(a.isWriter());
        QVERIFY(b.isWriter());
    }
};

QTEST_GUILESS_MAIN(TstCore)
#include "tst_core.moc"
