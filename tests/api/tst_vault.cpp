// SPDX-License-Identifier: MIT
// VaultStore: all desktop secrets in one keychain item, lazy migration of the old one-item-per-secret layout.
#include "token_store.h"
#include "vault_store.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>
#include <QtTest>

using namespace abp;

namespace {
// In-memory keychain. Replies after a zero-timer like the real jobs do, and records every call.
class FakeKeychain : public IKeychainBackend {
public:
    QHash<QString, QString> items;   // "service/key" -> value
    QStringList log;                 // "read key", "write key", "delete key"
    QSet<QString> failWrite, failDelete, failRead;
    int maxInFlight = 0;
    int inFlight = 0;
    static QString k(const QString &s, const QString &key) { return s + QLatin1Char('/') + key; }
    int count(const QString &what) const { return int(log.filter(what).size()); }
    void read(const QString &s, const QString &key, std::function<void(const QString &, bool, const QString &)> cb) override
    {
        log << "read " + key;
        later([=] {
            if (failRead.contains(key)) return cb({}, false, QStringLiteral("locked"));
            const QString id = k(s, key);
            cb(items.value(id), items.contains(id), {});
        });
    }
    void write(const QString &s, const QString &key, const QString &v, std::function<void(const QString &)> cb) override
    {
        log << "write " + key;
        later([=] {
            if (failWrite.contains(key)) return cb(QStringLiteral("refused"));
            items.insert(k(s, key), v);
            cb({});
        });
    }
    void remove(const QString &s, const QString &key, std::function<void(const QString &)> cb) override
    {
        log << "delete " + key;
        later([=] {
            if (failDelete.contains(key)) return cb(QStringLiteral("refused"));
            items.remove(k(s, key));
            cb({});
        });
    }
private:
    void later(std::function<void()> f)
    {
        maxInFlight = qMax(maxInFlight, ++inFlight);
        QTimer::singleShot(0, [this, f] { --inFlight; f(); });
    }
};

struct Result { bool done = false; QString value, error; };
const QString kVault = QStringLiteral("oriel/vault");
const QString kAcctA = QStringLiteral("alice@https://abs.example.com");
const QString kAcctB = QStringLiteral("bob@https://abs.example.com");
}

class TstVault : public QObject {
    Q_OBJECT
    QJsonObject vaultItems(const FakeKeychain &kc) const
    {
        return QJsonDocument::fromJson(kc.items.value(kVault).toUtf8()).object().value("items").toObject();
    }
    Result readSync(VaultStore &v, const QString &a)
    {
        Result r;
        v.read(a, [&r](const QString &val, const QString &e) { r = {true, val, e}; });
        [&] { QTRY_VERIFY_WITH_TIMEOUT(r.done, 2000); }();
        return r;
    }
    QString writeSync(VaultStore &v, const QString &a, const QString &t)
    {
        Result r;
        v.write(a, t, [&r](const QString &e) { r = {true, {}, e}; });
        [&] { QTRY_VERIFY_WITH_TIMEOUT(r.done, 2000); }();
        return r.error;
    }
    QString removeSync(VaultStore &v, const QString &a)
    {
        Result r;
        v.remove(a, [&r](const QString &e) { r = {true, {}, e}; });
        [&] { QTRY_VERIFY_WITH_TIMEOUT(r.done, 2000); }();
        return r.error;
    }
private slots:
    void writeThenReadUsesOneItem()
    {
        FakeKeychain kc;
        VaultStore v(&kc);
        QCOMPARE(writeSync(v, kAcctA, "tokA"), QString());
        QCOMPARE(writeSync(v, kAcctA + "#refresh", "refA"), QString());
        QCOMPARE(writeSync(v, "oriel:gateway-key", "KEY"), QString());
        QCOMPARE(kc.items.size(), 1);   // one keychain item, however many secrets
        QVERIFY(kc.items.contains(kVault));
        QCOMPARE(readSync(v, kAcctA).value, QStringLiteral("tokA"));
        QCOMPARE(vaultItems(kc).size(), 3);
    }
    void aLaunchReadsTheKeychainOnce()
    {
        FakeKeychain kc;
        {
            VaultStore v(&kc);
            writeSync(v, kAcctA, "tokA");
            writeSync(v, kAcctB, "tokB");
            writeSync(v, "bookbridge:bob", "pw");
        }
        kc.log.clear();
        VaultStore fresh(&kc);   // a new launch
        QCOMPARE(readSync(fresh, kAcctA).value, QStringLiteral("tokA"));
        QCOMPARE(readSync(fresh, kAcctB).value, QStringLiteral("tokB"));
        QCOMPARE(readSync(fresh, "bookbridge:bob").value, QStringLiteral("pw"));
        QCOMPARE(readSync(fresh, kAcctA).value, QStringLiteral("tokA"));
        QCOMPARE(kc.log, QStringList{"read vault"});
    }
    void migrationMovesOldItemsIntoTheVaultAndDeletesThem()
    {
        FakeKeychain kc;
        kc.items["oriel/" + kAcctA] = "tokA";
        kc.items["oriel/" + kAcctA + "#refresh"] = "refA";
        kc.items["oriel/oriel:gateway-key"] = "KEY";
        kc.items["oriel/oriel:cf-access"] = "cf";
        {
            VaultStore v(&kc);
            QCOMPARE(readSync(v, kAcctA).value, QStringLiteral("tokA"));
            QCOMPARE(readSync(v, kAcctA + "#refresh").value, QStringLiteral("refA"));
            QCOMPARE(readSync(v, "oriel:gateway-key").value, QStringLiteral("KEY"));
            QCOMPARE(readSync(v, "oriel:cf-access").value, QStringLiteral("cf"));
        }
        QCOMPARE(kc.items.size(), 1);   // the four old items are gone
        QCOMPARE(vaultItems(kc).size(), 4);
        kc.log.clear();
        VaultStore fresh(&kc);          // next launch: no old-item lookups at all
        QCOMPARE(readSync(fresh, kAcctA).value, QStringLiteral("tokA"));
        QCOMPARE(readSync(fresh, "oriel:gateway-key").value, QStringLiteral("KEY"));
        QCOMPARE(kc.log, QStringList{"read vault"});
    }
    void aMissingAccountIsAbsentNotAnError()
    {
        FakeKeychain kc;
        VaultStore v(&kc);
        const Result r = readSync(v, kAcctA);
        QVERIFY(r.value.isEmpty() && r.error.isEmpty());
        QCOMPARE(kc.count("read " + kAcctA), 1);
        readSync(v, kAcctA);
        QCOMPARE(kc.count("read " + kAcctA), 1);   // the miss is remembered
        QVERIFY(kc.items.isEmpty());               // and a pure read of nothing writes nothing
    }
    void failedVaultWriteLeavesOldItemsIntact()
    {
        FakeKeychain kc;
        kc.items["oriel/" + kAcctA] = "tokA";
        kc.failWrite << "vault";
        VaultStore v(&kc);
        QCOMPARE(readSync(v, kAcctA).value, QStringLiteral("tokA"));   // the caller still gets the token
        QCOMPARE(kc.items.value("oriel/" + kAcctA), QStringLiteral("tokA"));   // old item NOT deleted
        QVERIFY(!kc.items.contains(kVault));
        QCOMPARE(kc.count("delete"), 0);
        kc.failWrite.clear();                                          // keychain recovers: migration is retried
        QCOMPARE(readSync(v, kAcctA).value, QStringLiteral("tokA"));
        QVERIFY(kc.items.contains(kVault));
        QVERIFY(!kc.items.contains("oriel/" + kAcctA));
    }
    void failedOldItemDeleteIsHarmless()
    {
        FakeKeychain kc;
        kc.items["oriel/" + kAcctA] = "tokA";
        kc.failDelete << kAcctA;
        VaultStore v(&kc);
        QCOMPARE(readSync(v, kAcctA).value, QStringLiteral("tokA"));
        QCOMPARE(vaultItems(kc).value(kAcctA).toString(), QStringLiteral("tokA"));
        QVERIFY(kc.items.contains("oriel/" + kAcctA));                 // stale copy remains, vault is authoritative
        writeSync(v, kAcctA, "tokA2");
        VaultStore fresh(&kc);
        QCOMPARE(readSync(fresh, kAcctA).value, QStringLiteral("tokA2"));   // never resurrects the stale one
    }
    void unreadableVaultIsAnErrorAndIsNeverOverwritten()
    {
        FakeKeychain kc;
        kc.items[kVault] = QStringLiteral("{\"v\":1,\"items\":{\"x\":\"keep\"},\"checked\":[]}");
        kc.failRead << "vault";
        VaultStore v(&kc);
        QVERIFY(!readSync(v, "x").error.isEmpty());
        QVERIFY(!writeSync(v, "y", "z").isEmpty());
        QVERIFY(kc.items.value(kVault).contains("keep"));
        kc.failRead.clear();
        QCOMPARE(readSync(v, "x").value, QStringLiteral("keep"));      // retried, not stuck
        kc.items[kVault] = QStringLiteral("not json");
        VaultStore broken(&kc);
        QVERIFY(!readSync(broken, "x").error.isEmpty());
        QVERIFY(!writeSync(broken, "x", "y").isEmpty());
        QCOMPARE(kc.items.value(kVault), QStringLiteral("not json"));
    }
    void failedWriteIsRolledBackInTheCache()
    {
        FakeKeychain kc;
        VaultStore v(&kc);
        QCOMPARE(writeSync(v, kAcctA, "old"), QString());
        kc.failWrite << "vault";
        QVERIFY(!writeSync(v, kAcctA, "new").isEmpty());
        QCOMPARE(readSync(v, kAcctA).value, QStringLiteral("old"));
        QVERIFY(!removeSync(v, kAcctA).isEmpty());
        QCOMPARE(readSync(v, kAcctA).value, QStringLiteral("old"));
    }
    void removeDeletesVaultEntryAndAnyOldItem()
    {
        FakeKeychain kc;
        kc.items["oriel/" + kAcctA] = "tokA";   // never migrated
        VaultStore v(&kc);
        writeSync(v, kAcctB, "tokB");
        QCOMPARE(removeSync(v, kAcctA), QString());
        QVERIFY(!kc.items.contains("oriel/" + kAcctA));
        QCOMPARE(readSync(v, kAcctA).value, QString());
        QCOMPARE(removeSync(v, kAcctB), QString());
        VaultStore fresh(&kc);
        QCOMPARE(readSync(fresh, kAcctB).value, QString());
        QCOMPARE(readSync(fresh, kAcctA).value, QString());
    }
    void multipleAccountsAndSameValueWriteIsFree()
    {
        FakeKeychain kc;
        VaultStore v(&kc);
        writeSync(v, kAcctA, "a");
        writeSync(v, kAcctB, "b");
        const int writes = kc.count("write vault");
        QCOMPARE(writeSync(v, kAcctB, "b"), QString());
        QCOMPARE(kc.count("write vault"), writes);
        QCOMPARE(readSync(v, kAcctA).value, QStringLiteral("a"));
        QCOMPARE(readSync(v, kAcctB).value, QStringLiteral("b"));
    }
    void malformedBlobsAreUnreadableAndUntouched_data()
    {
        QTest::addColumn<QString>("blob");
        QTest::newRow("number value") << R"({"v":1,"items":{"x":123},"checked":[]})";
        QTest::newRow("object value") << R"({"v":1,"items":{"x":{"a":"b"}},"checked":[]})";
        QTest::newRow("null value") << R"({"v":1,"items":{"x":null},"checked":[]})";
        QTest::newRow("checked member number") << R"({"v":1,"items":{},"checked":["a",5]})";
        QTest::newRow("checked not an array") << R"({"v":1,"items":{},"checked":"a"})";
        QTest::newRow("pending member bool") << R"({"v":1,"items":{},"checked":[],"pending_delete":[true]})";
        QTest::newRow("items not an object") << R"({"v":1,"items":[],"checked":[]})";
        QTest::newRow("wrong version") << R"({"v":2,"items":{},"checked":[]})";
    }
    void malformedBlobsAreUnreadableAndUntouched()
    {
        QFETCH(QString, blob);
        FakeKeychain kc;
        kc.items[kVault] = blob;
        VaultStore v(&kc);
        QVERIFY(!readSync(v, "x").error.isEmpty());
        QVERIFY(!writeSync(v, "x", "y").isEmpty());
        QVERIFY(!removeSync(v, "x").isEmpty());
        QCOMPARE(kc.items.value(kVault), blob);   // never rewritten
        QCOMPARE(kc.count("write"), 0);
        QCOMPARE(kc.count("delete"), 0);
    }
    void blobWithoutPendingListStillLoads()
    {
        FakeKeychain kc;
        kc.items[kVault] = QStringLiteral(R"({"v":1,"items":{"x":"1"},"checked":["x"]})");
        VaultStore v(&kc);
        QCOMPARE(readSync(v, "x").value, QStringLiteral("1"));
    }
    void removeRetriesAFailedOldItemDelete()
    {
        FakeKeychain kc;
        kc.items["oriel/" + kAcctA] = "tokA";   // never migrated
        kc.failDelete << kAcctA;
        VaultStore v(&kc);
        QVERIFY(!removeSync(v, kAcctA).isEmpty());                     // not reported as removed: the old copy is still there
        QVERIFY(kc.items.contains("oriel/" + kAcctA));
        QVERIFY(QJsonDocument::fromJson(kc.items.value(kVault).toUtf8()).object().value("pending_delete").toArray().contains(kAcctA));
        QVERIFY(!removeSync(v, kAcctA).isEmpty());                     // still failing: still an error
        kc.failDelete.clear();
        QCOMPARE(removeSync(v, kAcctA), QString());                    // retried and gone
        QVERIFY(!kc.items.contains("oriel/" + kAcctA));
        QVERIFY(QJsonDocument::fromJson(kc.items.value(kVault).toUtf8()).object().value("pending_delete").toArray().isEmpty());
        QCOMPARE(readSync(v, kAcctA).value, QString());
    }
    void failedCleanupAfterMigrationIsRetriedNextLaunch()
    {
        FakeKeychain kc;
        kc.items["oriel/" + kAcctA] = "tokA";
        kc.failDelete << kAcctA;
        {
            VaultStore v(&kc);
            QCOMPARE(readSync(v, kAcctA).value, QStringLiteral("tokA"));
        }
        QVERIFY(kc.items.contains("oriel/" + kAcctA));                 // stale copy survived the failed delete
        kc.failDelete.clear();
        VaultStore next(&kc);                                          // next launch: any operation retries the pending delete
        QCOMPARE(readSync(next, "unrelated").error, QString());
        QVERIFY(!kc.items.contains("oriel/" + kAcctA));
        QCOMPARE(readSync(next, kAcctA).value, QStringLiteral("tokA"));
        QVERIFY(QJsonDocument::fromJson(kc.items.value(kVault).toUtf8()).object().value("pending_delete").toArray().isEmpty());
    }
    void twoStoresOfOneServiceShareOneVault()
    {
        FakeKeychain kc;
        KeychainTokenStore a(nullptr, QStringLiteral("oriel"), &kc);   // e.g. Session
        KeychainTokenStore b(nullptr, QStringLiteral("oriel"), &kc);   // e.g. ReaderController
        auto w = [](KeychainTokenStore &s, const QString &acct, const QString &val) {
            bool done = false;
            s.write(acct, val, [&done](const QString &e) { QVERIFY(e.isEmpty()); done = true; });
            QTRY_VERIFY_WITH_TIMEOUT(done, 2000);
        };
        auto r = [](KeychainTokenStore &s, const QString &acct) {
            QString got = QStringLiteral("unset");
            s.read(acct, [&got](const QString &v, const QString &) { got = v; });
            for (int i = 0; i < 200 && got == QStringLiteral("unset"); ++i) QTest::qWait(10);
            return got;
        };
        w(a, kAcctA, "tokA-1");
        QCOMPARE(r(b, kAcctA), QStringLiteral("tokA-1"));              // a write via one is visible through the other
        w(b, kAcctA, "tokA-2");                                        // b refreshes the token
        w(a, "bookbridge:u", "pw");                                    // a then writes something else: must not revert b's value
        QCOMPARE(r(a, kAcctA), QStringLiteral("tokA-2"));
        QCOMPARE(vaultItems(kc).value(kAcctA).toString(), QStringLiteral("tokA-2"));
        QCOMPARE(vaultItems(kc).value("bookbridge:u").toString(), QStringLiteral("pw"));
        QCOMPARE(kc.count("read vault"), 1);                           // one load for both stores
        // concurrent, interleaved from both stores
        int finished = 0;
        for (int i = 0; i < 10; ++i) {
            a.write(QStringLiteral("a%1").arg(i), "x", [&finished](const QString &) { ++finished; });
            b.write(QStringLiteral("b%1").arg(i), "y", [&finished](const QString &) { ++finished; });
        }
        QTRY_COMPARE_WITH_TIMEOUT(finished, 20, 5000);
        QCOMPARE(kc.maxInFlight, 1);
        QCOMPARE(vaultItems(kc).size(), 22);                           // nothing lost
    }
    void aStoreOutlivingItsPeerKeepsWorking()
    {
        FakeKeychain kc;
        KeychainTokenStore a(nullptr, QStringLiteral("oriel"), &kc);
        {
            KeychainTokenStore b(nullptr, QStringLiteral("oriel"), &kc);
            bool done = false;
            b.write(kAcctA, "t", [&done](const QString &) { done = true; });
            QTRY_VERIFY_WITH_TIMEOUT(done, 2000);
        }
        QString got;
        a.read(kAcctA, [&got](const QString &v, const QString &) { got = v; });
        QTRY_COMPARE_WITH_TIMEOUT(got, QStringLiteral("t"), 2000);
    }
    void concurrentOperationsAreSerialized()
    {
        FakeKeychain kc;
        VaultStore v(&kc);
        int finished = 0;
        QStringList order;
        for (int i = 0; i < 20; ++i)
            v.write(QStringLiteral("acct%1").arg(i), QStringLiteral("v%1").arg(i), [&order, &finished, i](const QString &) {
                order << QString::number(i);
                ++finished;
            });
        v.remove("acct3", [&](const QString &) { order << "rm3"; ++finished; });
        QString got = QStringLiteral("unset");
        v.read("acct3", [&](const QString &val, const QString &) { got = val; ++finished; order << "read3"; });
        QTRY_COMPARE_WITH_TIMEOUT(finished, 22, 5000);
        QCOMPARE(kc.maxInFlight, 1);                                  // never two keychain calls at once
        QVERIFY(got.isEmpty());                                       // the read ran after the remove
        QVERIFY(order.indexOf("rm3") > order.indexOf("3"));
        QVERIFY(order.indexOf("read3") > order.indexOf("rm3"));
        QCOMPARE(vaultItems(kc).size(), 19);                          // no lost update: every other write survived
        VaultStore fresh(&kc);
        QCOMPARE(readSync(fresh, "acct19").value, QStringLiteral("v19"));
        QCOMPARE(readSync(fresh, "acct0").value, QStringLiteral("v0"));
    }
};

QTEST_MAIN(TstVault)
#include "tst_vault.moc"
