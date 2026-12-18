// SPDX-License-Identifier: MIT
#include "mock_server.h"
#include "session.h"
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace abp;

// In-memory stand-in for the keychain.
class MemStore : public ITokenStore {
public:
    QHash<QString, QString> map;
    bool failWrites = false;
    void read(const QString &a, std::function<void(const QString &, const QString &)> cb) override { cb(map.value(a), {}); }
    void write(const QString &a, const QString &t, std::function<void(const QString &)> cb) override
    {
        if (failWrites) return cb("no keychain");
        map.insert(a, t); cb({});
    }
    void remove(const QString &a, std::function<void(const QString &)> cb) override { map.remove(a); cb({}); }
};

class TstSession : public QObject {
    Q_OBJECT
    QTemporaryDir dir;
    MockAbs *srv = nullptr;
    MemStore store;
    QSettings *settings = nullptr;
    QString token() const { return QString::fromLatin1(MockAbs::kToken); }
private slots:
    void init()
    {
        srv = new MockAbs(this);
        store.map.clear(); store.failWrites = false;
        settings = new QSettings(dir.filePath("s.ini"), QSettings::IniFormat, this);
        settings->clear();
    }
    void cleanup() { delete settings; delete srv; }

    void loginStoresTokenInStoreNotSettings()
    {
        Session s(nullptr, nullptr, &store, settings);
        QSignalSpy sp(&s, &Session::changed);
        s.login(srv->url().toString(), "alice", MockAbs::kPassword);
        QVERIFY(s.busy());
        QTRY_VERIFY(s.loggedIn());
        QVERIFY(!s.busy());
        QCOMPARE(s.username(), QString("alice"));
        QCOMPARE(store.map.size(), 1);
        QCOMPARE(store.map.values().first(), token());
        // nothing secret on disk
        settings->sync();
        QFile f(dir.filePath("s.ini"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QVERIFY(!f.readAll().contains(MockAbs::kToken));
        QVERIFY(!f.fileName().isEmpty());
    }
    // ABS 2.26+: the refresh token is kept next to the access token, survives a restart, and an expired access token
    // is refreshed silently on the next start (no sign-out).
    void refreshTokenIsStoredAndUsedAfterRestart()
    {
        srv->loginReturnsTokens = true;
        srv->refreshTokenValue = "REFRESH-1";
        {
            Session s(nullptr, nullptr, &store, settings);
            s.login(srv->url().toString(), "alice", MockAbs::kPassword);
            QTRY_VERIFY(s.loggedIn());
        }
        QCOMPARE(store.map.size(), 2);
        QVERIFY(store.map.values().contains("REFRESH-1"));
        srv->validToken = "ACCESS-2";                    // the stored access token has expired meanwhile
        Session again(nullptr, nullptr, &store, settings);
        again.restore();
        QTRY_VERIFY(again.loggedIn());
        QCOMPARE(again.client()->token(), QStringLiteral("ACCESS-2"));
        QVERIFY(store.map.values().contains("ACCESS-2"));   // the new token was saved for the next start
        again.logout();
        QVERIFY(store.map.isEmpty());
    }
    void loginFailureSetsError()
    {
        Session s(nullptr, nullptr, &store, settings);
        s.login(srv->url().toString(), "alice", "wrong");
        QTRY_VERIFY(!s.busy());
        QVERIFY(!s.loggedIn());
        QVERIFY(!s.error().isEmpty());
        QVERIFY(store.map.isEmpty());
        QVERIFY(!settings->contains("server/username"));
    }
    void loginRejectsEmptyFields()
    {
        Session s(nullptr, nullptr, &store, settings);
        s.login("", "", "");
        QVERIFY(!s.loggedIn() && !s.busy() && !s.error().isEmpty());
        QCOMPARE(srv->seen.size(), 0);
    }
    void keychainUnavailableStillLogsInWithWarning()
    {
        store.failWrites = true;
        Session s(nullptr, nullptr, &store, settings);
        s.login(srv->url().toString(), "alice", MockAbs::kPassword);
        QTRY_VERIFY(s.loggedIn());
        QVERIFY(!s.error().isEmpty());
        QVERIFY(!s.error().contains(token()));
    }
    void restoreAfterRestart()
    {
        {
            Session s(nullptr, nullptr, &store, settings);
            s.login(srv->url().toString(), "alice", MockAbs::kPassword);
            QTRY_VERIFY(s.loggedIn());
        }
        srv->seen.clear();
        Session s2(nullptr, nullptr, &store, settings);
        QVERIFY(!s2.loggedIn());
        s2.restore();
        QTRY_VERIFY(s2.loggedIn());
        QCOMPARE(s2.username(), QString("alice"));
        QCOMPARE(srv->count("GET", "/api/me"), 1);
        QCOMPARE(srv->last().headers.value("authorization"), QByteArray("Bearer ") + MockAbs::kToken);
    }
    void restoreWithRevokedTokenSignsOut()
    {
        settings->setValue("server/url", srv->url().toString());
        settings->setValue("server/username", "alice");
        store.map.insert("alice@" + srv->url().toString(), "stale-token");
        Session s(nullptr, nullptr, &store, settings);
        s.restore();
        QTRY_VERIFY(!s.busy());
        QVERIFY(!s.loggedIn());
        QVERIFY(!s.error().isEmpty());
        QVERIFY(store.map.isEmpty());
    }
    void restoreWithServerDownKeepsSession()
    {
        settings->setValue("server/url", "http://127.0.0.1:1");
        settings->setValue("server/username", "alice");
        store.map.insert("alice@http://127.0.0.1:1", token());
        Session s(nullptr, nullptr, &store, settings);
        s.restore();
        QTRY_VERIFY(!s.busy());
        QVERIFY(s.loggedIn());
        QVERIFY(!s.error().isEmpty());
        QCOMPARE(store.map.size(), 1);
    }
    void restoreWithNothingStored()
    {
        Session s(nullptr, nullptr, &store, settings);
        s.restore();
        QVERIFY(!s.loggedIn() && !s.busy());
    }
    void logoutClearsEverything()
    {
        Session s(nullptr, nullptr, &store, settings);
        s.login(srv->url().toString(), "alice", MockAbs::kPassword);
        QTRY_VERIFY(s.loggedIn());
        s.logout();
        QVERIFY(!s.loggedIn());
        QVERIFY(store.map.isEmpty());
        QVERIFY(!s.client()->hasToken());
        QVERIFY(!settings->contains("server/username"));
    }
};
QTEST_MAIN(TstSession)
#include "tst_session.moc"
