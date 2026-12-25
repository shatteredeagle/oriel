// SPDX-License-Identifier: MIT
// The Android core host and token store contract, on a desktop: serviceCoreOptions, startCoreWith / stopCore (one core,
// one writer, restart), the last-played record (written on pause, survives a restart, never autoplays), and the
// VaultTokenStore marshalling over a fake vault (the Keystore side is tested on a device, tools/android-harness/a2-harness).
#include "api/platform/android/token_store_android.h"
#include "app/android/core_host.h"
#include "fakes.h"
#include "mock_server.h"
#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

using namespace abp;
using namespace abp::android;

namespace {
struct MemoryStore : ITokenStore {
    QHash<QString, QString> tokens;
    void read(const QString &a, std::function<void(const QString &, const QString &)> cb) override { cb(tokens.value(a), {}); }
    void write(const QString &a, const QString &t, std::function<void(const QString &)> cb) override { tokens.insert(a, t); cb({}); }
    void remove(const QString &a, std::function<void(const QString &)> cb) override { tokens.remove(a); cb({}); }
};

// A vault that behaves like TokenVault: AAD-less here, but a missing/undecryptable entry is "empty, no error".
struct FakeVault : IVault {
    QHash<QString, QString> *data;
    bool failWrites = false, failReads = false;
    explicit FakeVault(QHash<QString, QString> *d) : data(d) {}
    bool get(const QString &a, QString *t, QString *e) override
    {
        if (failReads) { *e = "keystore unavailable"; return false; }
        *t = data->value(a);
        return true;
    }
    bool put(const QString &a, const QString &t, QString *e) override
    {
        if (failWrites) { *e = "keystore write failed"; return false; }
        data->insert(a, t);
        return true;
    }
    bool del(const QString &a, QString *) override { data->remove(a); return true; }
};
} // namespace

class TstCoreHost : public QObject {
    Q_OBJECT
    QTemporaryDir dir;
    abptest::FakeOutput *out = nullptr;
    MemoryStore store;

    CoreParts parts()
    {
        out = new abptest::FakeOutput(QCoreApplication::instance());
        CoreParts p;
        p.output = out;
        p.tokenStore = &store;
        return p;
    }
    static QJsonObject readJson(const QString &p) { QFile f(p); return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject(); }

private slots:
    void init() { QVERIFY(dir.isValid()); }
    void cleanup() { stopCore(); QDir(dir.path()).removeRecursively(); QDir().mkpath(dir.path()); store.tokens.clear(); }

    // ---- token store contract
    void vaultStoreRoundTripAndRefreshEntry()
    {
        QHash<QString, QString> data;
        VaultTokenStore s(std::make_unique<FakeVault>(&data));
        const QString acct = "alice@http://tower:13378";
        QString token = "x", err = "x";
        s.read(acct, [&](const QString &t, const QString &e) { token = t; err = e; });
        QVERIFY(token.isEmpty() && err.isEmpty());                    // missing: empty token, no error
        s.write(acct, "access-1", [&](const QString &e) { err = e; });
        QVERIFY(err.isEmpty());
        s.write(acct + "#refresh", "refresh-1", [&](const QString &e) { err = e; });
        QVERIFY(err.isEmpty());
        s.read(acct, [&](const QString &t, const QString &e) { token = t; err = e; });
        QCOMPARE(token, QString("access-1"));
        s.read(acct + "#refresh", [&](const QString &t, const QString &e) { token = t; err = e; });
        QCOMPARE(token, QString("refresh-1"));
        s.remove(acct, [&](const QString &e) { err = e; });
        QVERIFY(err.isEmpty());
        s.read(acct, [&](const QString &t, const QString &) { token = t; });
        QVERIFY(token.isEmpty());
        s.read(acct + "#refresh", [&](const QString &t, const QString &) { token = t; });
        QCOMPARE(token, QString("refresh-1"));                         // independent entry
        s.remove("never-existed", [&](const QString &e) { err = e; });
        QVERIFY(err.isEmpty());                                       // removing a missing entry is fine
    }

    void vaultStoreSurfacesRealFailuresOnly()
    {
        QHash<QString, QString> data;
        auto v = std::make_unique<FakeVault>(&data);
        FakeVault *raw = v.get();
        VaultTokenStore s(std::move(v));
        QString err;
        raw->failWrites = true;
        s.write("a", "t", [&](const QString &e) { err = e; });
        QCOMPARE(err, QString("keystore write failed"));
        raw->failReads = true;
        QString token = "keep", rerr;
        s.read("a", [&](const QString &t, const QString &e) { token = t; rerr = e; });
        QVERIFY(token.isEmpty());
        QCOMPARE(rerr, QString("keystore unavailable"));
    }

    void sessionUsesTheStoreForAccessAndRefresh()
    {
        // Session keeps both tokens in the store under <user>@<url> and <user>@<url>#refresh (and never anywhere else)
        MockAbs mock;
        QHash<QString, QString> data;
        VaultTokenStore vs(std::make_unique<FakeVault>(&data));
        QSettings s1(dir.filePath("s1.ini"), QSettings::IniFormat), s2(dir.filePath("s2.ini"), QSettings::IniFormat);
        CoreParts p = parts();
        p.tokenStore = &vs;
        QVERIFY(startCoreWith(dir.filePath("d"), p) == 0);
        core()->session()->login(mock.url().toString(), "alice", QString::fromLatin1(MockAbs::kPassword));
        QTRY_VERIFY2(core()->session()->loggedIn(), qPrintable(core()->session()->error()));
        QVERIFY(!data.isEmpty());
        for (const QString &k : data.keys()) QVERIFY(k.startsWith("alice@"));
        for (auto it = data.cbegin(); it != data.cend(); ++it) QVERIFY(!it.value().isEmpty());
        // nothing but the store holds the token
        const QStringList files = QDir(dir.filePath("d")).entryList(QDir::Files | QDir::NoDotAndDotDot);
        for (const QString &f : files) {
            QFile ff(dir.filePath("d/" + f));
            QVERIFY(ff.open(QIODevice::ReadOnly));
            QVERIFY2(!ff.readAll().contains(MockAbs::kToken), qPrintable(f));
        }
        // restore after a restart signs in from the store alone
        stopCore();
        CoreParts p2 = parts();
        p2.tokenStore = &vs;
        QVERIFY(startCoreWith(dir.filePath("d"), p2) == 0);
        QTRY_VERIFY(core()->session()->loggedIn());
    }

    // ---- core host
    void serviceOptionsAreWriterEnforcedWithSnapshotAndCatalog()
    {
        QSettings a(dir.filePath("a.ini"), QSettings::IniFormat), b(dir.filePath("b.ini"), QSettings::IniFormat);
        CoreParts p;
        const CoreOptions o = serviceCoreOptions(dir.filePath("d"), p, &a, &b);
        QCOMPARE(o.writerMode, CoreOptions::WriterMode::Enforce);
        QVERIFY(o.browseSnapshot);
        QVERIFY(o.persistCatalog);
        QVERIFY(!o.player.autoPlayOnLoad);
        QCOMPARE(o.player.headsetMode, QStringLiteral("skip"));          // headset buttons skip by seconds on the phone (desktop keeps chapters)
        QVERIFY(!o.mediaSession);                                      // no session object, none published
        QCOMPARE(o.dataDir, dir.filePath("d"));
        QCOMPARE(o.downloadsDir, dir.filePath("d/downloads"));
        QVERIFY(o.settings == &a && o.sessionSettings == &b);
    }

    void startsOneHeadlessCoreAndShutsDownCleanly()
    {
        QVERIFY(QCoreApplication::instance()->metaObject()->className() == QByteArray("QCoreApplication"));
        QVERIFY(core() == nullptr);
        QCOMPARE(startCoreWith(dir.filePath("d"), parts()), 0);
        QVERIFY(core() && core()->isWriter());
        QCOMPARE(core()->dataDir(), dir.filePath("d"));
        QVERIFY(QFile::exists(dir.filePath("d/writer.lock")));
        QCOMPARE(startCoreWith(dir.filePath("d"), parts()), 3);         // ONE core
        stopCore();
        QVERIFY(core() == nullptr);
        stopCore();                                                    // twice is fine
        QCOMPARE(startCoreWith(dir.filePath("d"), parts()), 0);          // and it can start again
        QVERIFY(core()->isWriter());
    }

    void refusesWithoutAWritableDataDir()
    {
        QFile f(dir.filePath("file")); QVERIFY(f.open(QIODevice::WriteOnly)); f.close();
        QCOMPARE(startCoreWith(dir.filePath("file/sub"), parts()), 4);
        QVERIFY(core() == nullptr);
    }

    // ---- last played
    void lastPlayedIsWrittenOnPauseSurvivesRestartAndNeverAutoplays()
    {
        MockAbs mock;
        QCOMPARE(startCoreWith(dir.filePath("d"), parts()), 0);
        QVERIFY(!lastPlayed().isValid());
        core()->session()->login(mock.url().toString(), "alice", QString::fromLatin1(MockAbs::kPassword));
        QTRY_VERIFY(core()->session()->loggedIn());
        QVERIFY(loadBook("li_fixture_threefile", false));
        QTRY_VERIFY2(core()->player()->hasBook(), qPrintable(core()->player()->error()));
        QVERIFY(!core()->player()->playing());                          // loading never plays by itself
        QVERIFY(!out->playing);
        core()->player()->play();
        QVERIFY(core()->player()->playing());
        out->advance(42000);
        core()->player()->tick();
        core()->player()->pause();
        const QString f = LastPlayedTracker::filePath(dir.filePath("d"));
        QTRY_VERIFY(QFile::exists(f));
        const QJsonObject j = readJson(f);
        QCOMPARE(j.value("bookId").toString(), QString("li_fixture_threefile"));
        QVERIFY(j.value("positionSec").toDouble() >= 41.0);
        QVERIFY(j.value("durationSec").toDouble() > 0);
        QVERIFY(!j.value("title").toString().isEmpty());
        QVERIFY(!QJsonDocument(j).toJson().contains(MockAbs::kToken));
        const double pos = j.value("positionSec").toDouble();

        // stop (unloads the book) must not erase the record; restart reads it back with no playback
        core()->player()->stop();
        QCOMPARE(readJson(f).value("bookId").toString(), QString("li_fixture_threefile"));
        stopCore();
        QCOMPARE(startCoreWith(dir.filePath("d"), parts()), 0);
        const LastPlayedInfo l = lastPlayed();
        QVERIFY(l.isValid());
        QCOMPARE(l.bookId, QString("li_fixture_threefile"));
        QCOMPARE(l.positionSec, pos);
        QVERIFY(!core()->player()->hasBook());
        QVERIFY(!core()->player()->playing());                           // a restart never autoplays
        QCOMPARE(out->playing, false);
        QTRY_VERIFY(core()->session()->loggedIn() || !core()->session()->busy());
        QVERIFY(loadLastPlayed());                                       // parks the book, still silent
        QTRY_VERIFY(core()->player()->hasBook());
        QVERIFY(!core()->player()->playing());
        QVERIFY(!out->playing);
        // an explicit "play this book" does play, once loaded
        QVERIFY(loadBook("li_fixture_threefile", true));
        QTRY_VERIFY(core()->player()->playing());
    }

    // R3P-1: "play this book" from the car must reach the output as setSource, play (never play, setSource, play).
    void playThisBookHandsTheOutputSetSourceThenPlay()
    {
        MockAbs mock;
        QCOMPARE(startCoreWith(dir.filePath("d"), parts()), 0);
        core()->session()->login(mock.url().toString(), "alice", QString::fromLatin1(MockAbs::kPassword));
        QTRY_VERIFY(core()->session()->loggedIn());
        out->trace.clear();
        QVERIFY(loadBook("li_fixture_threefile", true));
        QTRY_VERIFY(core()->player()->playing());
        QTRY_VERIFY(out->playing);
        QCOMPARE(out->trace, (QStringList{QStringLiteral("setSource"), QStringLiteral("play")}));
    }

    // R3P-1: a superseded one-shot must not fire when its book loads later for another reason.
    void aSupersededPlayRequestDoesNotFire()
    {
        MockAbs mock;
        QCOMPARE(startCoreWith(dir.filePath("d"), parts()), 0);
        core()->session()->login(mock.url().toString(), "alice", QString::fromLatin1(MockAbs::kPassword));
        QTRY_VERIFY(core()->session()->loggedIn());
        QVERIFY(loadBook("li_fixture_threefile", true));
        QVERIFY(loadBook("li_fixture_threefile", false));   // newest request wins: a plain park
        QTRY_VERIFY(core()->player()->hasBook());
        QTest::qWait(100);
        QVERIFY(!core()->player()->playing());
    }

    // R3P-9: a request that comes before the session is restored waits for it instead of failing at an empty address.
    void aRequestBeforeTheSessionIsReadyWaitsForIt()
    {
        MockAbs mock;
        QCOMPARE(startCoreWith(dir.filePath("d"), parts()), 0);
        if (core()->session()->ready()) core()->session()->logout();   // nothing restored in this test: make it the not-yet-ready case below
        // A fresh core with no saved sign-in settles at once; log in, then start another core to model a late restore.
        core()->session()->login(mock.url().toString(), "alice", QString::fromLatin1(MockAbs::kPassword));
        QTRY_VERIFY(core()->session()->loggedIn());
        stopCore();
        QCOMPARE(startCoreWith(dir.filePath("d"), parts()), 0);
        QVERIFY(loadBook("li_fixture_threefile", true));              // possibly before restore() has finished
        QTRY_VERIFY2(core()->player()->playing(), qPrintable(core()->player()->error()));
        QVERIFY(core()->player()->error().isEmpty());
    }

    // R3P-2: after the access token rotated, the next file handed to the output carries the current token, and a paused book
    // is handed to the output again with it.
    void aRefreshedTokenReachesTheOutput()
    {
        MockAbs mock;
        mock.loginReturnsTokens = true;
        mock.refreshTokenValue = "R1";
        QCOMPARE(startCoreWith(dir.filePath("d"), parts()), 0);
        core()->session()->login(mock.url().toString(), "alice", QString::fromLatin1(MockAbs::kPassword));
        QTRY_VERIFY(core()->session()->loggedIn());
        QVERIFY(loadBook("li_fixture_threefile", false));
        QTRY_VERIFY2(core()->player()->hasBook(), qPrintable(core()->player()->error()));
        QVERIFY(!out->sources.isEmpty());
        QVERIFY(out->sources.last().first.toString().contains(QString::fromLatin1(MockAbs::kToken)));
        const int before = out->sources.size();
        bool refreshed = false;
        core()->client()->refreshAccessToken([&](bool ok) { refreshed = ok; });
        QTRY_VERIFY(refreshed);
        QTRY_VERIFY(out->sources.size() > before);                           // the paused book was handed over again
        QVERIFY(out->sources.last().first.toString().contains(QStringLiteral("token=ACCESS-2")));
        QVERIFY(!out->sources.last().first.toString().contains(QString::fromLatin1(MockAbs::kToken)));
    }

    void lastPlayedFallsBackToTheAudioPositionQueue()
    {
        QDir().mkpath(dir.filePath("d/downloads"));
        QFile f(dir.filePath("d/downloads/audio-positions.json"));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(R"({"version":1,"positions":[{"id":"old","pos":1,"dur":9,"savedAt":1000,"title":"Old","author":"A"},
                {"id":"new","pos":77.5,"dur":900,"savedAt":5000,"title":"New","author":"B"}]})");
        f.close();
        const LastPlayedInfo l = LastPlayedTracker::load(dir.filePath("d"));
        QCOMPARE(l.bookId, QString("new"));
        QCOMPARE(l.positionSec, 77.5);
        QCOMPARE(l.title, QString("New"));
        // a newer lastplayed.json wins
        QFile g(LastPlayedTracker::filePath(dir.filePath("d")));
        QVERIFY(g.open(QIODevice::WriteOnly));
        g.write(R"({"bookId":"fresh","title":"F","author":"C","positionSec":3,"durationSec":10,"savedAt":9000})");
        g.close();
        QCOMPARE(LastPlayedTracker::load(dir.filePath("d")).bookId, QString("fresh"));
    }

    // The emulator flake (S2 "Your library is empty"): the park after start sent POST /play in the same moment as the library
    // load started, and the items request that followed could fail (the smoke mock read it from a keep-alive connection the
    // unread /play body had poisoned: HTTP 501). The catalog never tried again. Now the park waits until the library load
    // has finished, and a failed load retries by itself (the park does not wait for the retry).
    void startupParkWaitsForTheLibraryLoad_data()
    {
        QTest::addColumn<bool>("failFirstItems");
        QTest::newRow("load ok") << false;
        QTest::newRow("first items request fails") << true;
    }
    void startupParkWaitsForTheLibraryLoad()
    {
        QFETCH(bool, failFirstItems);
        MockAbs mock;
        QDir().mkpath(dir.filePath("d"));
        // A restart of a signed-in account, as on a phone: a data dir with no owner holds its files away from the first account
        // that signs in (accounts/), so the record must belong to the account that is restored at the start.
        QCOMPARE(startCoreWith(dir.filePath("d"), parts()), 0);
        core()->session()->login(mock.url().toString(), "alice", QString::fromLatin1(MockAbs::kPassword));
        QTRY_VERIFY2_WITH_TIMEOUT(core()->session()->loggedIn(), qPrintable(core()->session()->error()), 15000);
        QTRY_VERIFY_WITH_TIMEOUT(core()->library()->totalCount() > 0, 15000);
        stopCore();
        QFile g(LastPlayedTracker::filePath(dir.filePath("d")));
        QVERIFY(g.open(QIODevice::WriteOnly));
        // savedAt is newer than anything the sign-in's position sync adopts from the server into the audio-position queue
        // (stamped with the current time): the newest record wins the park.
        g.write(QStringLiteral(R"({"bookId":"li_fixture_threefile","title":"T","author":"A","positionSec":3,"durationSec":10,"savedAt":%1})")
                    .arg(QDateTime::currentMSecsSinceEpoch() + 3600 * 1000).toUtf8());
        g.close();
        mock.seen.clear();
        if (failFirstItems) mock.failOnce.insert("/api/libraries/", 501);   // "/api/libraries" (the list) is not matched
        QCOMPARE(startCoreWith(dir.filePath("d"), parts()), 0);
        core()->catalog()->setRetryDelays({300});
        parkLastPlayedAfterStart();
        QTRY_VERIFY_WITH_TIMEOUT(core()->session()->loggedIn(), 15000);   // restored from the saved session
        QTRY_VERIFY2_WITH_TIMEOUT(core()->player()->hasBook(), qPrintable(core()->player()->error()), 15000);   // parked
        QCOMPARE(core()->player()->bookId(), QString("li_fixture_threefile"));
        QVERIFY(!core()->player()->playing());
        auto itemsRequests = [&mock] {
            int n = 0;
            for (const SeenRequest &r : mock.seen) n += r.method == "GET" && r.path.startsWith("/api/libraries/");
            return n;
        };
        QTRY_VERIFY_WITH_TIMEOUT(itemsRequests() >= (failFirstItems ? 2 : 1) && !core()->catalog()->loading(), 15000);   // loaded (on the retry when the first failed)
        QVERIFY(core()->library()->totalCount() > 0);
        int items = 0, firstPlay = -1, firstItems = -1;
        for (int i = 0; i < mock.seen.size(); ++i) {
            const SeenRequest &r = mock.seen.at(i);
            if (r.method == "GET" && r.path.startsWith("/api/libraries/")) { if (!items++) firstItems = i; }
            if (r.method == "POST" && r.path.endsWith("/play") && firstPlay < 0) firstPlay = i;
        }
        QCOMPARE(items, failFirstItems ? 2 : 1);
        QVERIFY2(firstItems >= 0 && firstPlay > firstItems, "the park's POST /play went out before the library load had finished");
    }

    // No session, no park: nothing happens before the sign-in, and a book the user picked meanwhile is never replaced.
    void startupParkNeverReplacesAChosenBook()
    {
        MockAbs mock;
        QDir().mkpath(dir.filePath("d"));
        QFile g(LastPlayedTracker::filePath(dir.filePath("d")));
        QVERIFY(g.open(QIODevice::WriteOnly));
        g.write(R"({"bookId":"some-other-book","title":"T","author":"A","positionSec":3,"durationSec":10,"savedAt":9000})");
        g.close();
        QCOMPARE(startCoreWith(dir.filePath("d"), parts()), 0);
        parkLastPlayedAfterStart();
        QTest::qWait(50);
        QCOMPARE(mock.count("POST", "/api/items/"), 0);
        core()->session()->login(mock.url().toString(), "alice", QString::fromLatin1(MockAbs::kPassword));
        QTRY_VERIFY(core()->session()->loggedIn());
        QVERIFY(loadBook("li_fixture_threefile", false));                 // the user's choice, while the library loads
        QTRY_VERIFY(core()->library()->totalCount() > 0);
        QTRY_VERIFY(core()->player()->hasBook());
        QTest::qWait(100);
        QCOMPARE(core()->player()->bookId(), QString("li_fixture_threefile"));
        QCOMPARE(mock.count("POST", "/api/items/some-other-book"), 0);
    }
};

QTEST_GUILESS_MAIN(TstCoreHost)
#include "tst_core_host.moc"
