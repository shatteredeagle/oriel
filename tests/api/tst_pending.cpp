// SPDX-License-Identifier: MIT
// The on-disk store of ebook reading positions (offline reading) and the choice of where to open.
#include "ebook_pending.h"
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

using namespace abp;

class TstPending : public QObject {
    Q_OBJECT
    QTemporaryDir dir;
    QString file() const { return dir.filePath("pos.json"); }
private slots:
    void init() { QVERIFY(dir.isValid()); QFile::remove(file()); }

    void persistsAcrossRestarts()
    {
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        {
            EbookPendingStore s(file());
            s.put({"a", "epubcfi(/6/4!/4/1:3)", 0.25, -1, now, true});
            s.put({"b", "epubcfi(/6/8!/4/1:0)", 1.0, 1, now, true});
            s.markSynced("b", "epubcfi(/6/8!/4/1:0)");
        }
        EbookPendingStore s(file());
        QCOMPARE(s.size(), 2);
        QCOMPARE(s.get("a").cfi, QStringLiteral("epubcfi(/6/4!/4/1:3)"));
        QCOMPARE(s.get("a").savedAt, now);
        QVERIFY(s.get("a").dirty);
        QVERIFY(!s.get("b").dirty);
        QCOMPARE(s.get("b").finished, 1);
        QCOMPARE(s.dirtyIds(), QStringList{"a"});
    }
    void markSyncedOnlyForTheSamePosition()
    {
        EbookPendingStore s(file());
        s.put({"a", "epubcfi(/6/4!/1:1)", 0.1, -1, 1, true});
        s.put({"a", "epubcfi(/6/6!/1:1)", 0.2, -1, 2, true});          // read on while the first upload was in flight
        s.markSynced("a", "epubcfi(/6/4!/1:1)");                        // the first one lands: the newer is still unsent
        QVERIFY(s.get("a").dirty);
        s.markSynced("a", "epubcfi(/6/6!/1:1)");
        QVERIFY(!s.get("a").dirty);
    }
    void dropAndGarbage()
    {
        EbookPendingStore s(file());
        s.put({"a", "epubcfi(/6/4!/1:1)", 0.1, -1, 1, true});
        s.put({"", "epubcfi(/6/4!/1:1)", 0.1, -1, 1, true});            // ignored
        s.put({"x", "", 0.1, -1, 1, true});                              // ignored
        QCOMPARE(s.size(), 1);
        s.drop("a");
        QCOMPARE(s.size(), 0);
        QFile f(file());
        QVERIFY(f.open(QIODevice::WriteOnly)); f.write("{not json"); f.close();
        EbookPendingStore again(file());                                 // unreadable: starts empty, no crash
        QCOMPARE(again.size(), 0);
    }
    void oldSyncedEntriesAreForgotten()
    {
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        {
            EbookPendingStore s(file());
            s.put({"old", "epubcfi(/6/4!/1:1)", 0.1, -1, now - 200LL * 24 * 3600 * 1000, true});
            s.markSynced("old", "epubcfi(/6/4!/1:1)");
            s.put({"dirtyold", "epubcfi(/6/4!/1:1)", 0.1, -1, now - 200LL * 24 * 3600 * 1000, true});
        }
        {   // the retention counts from the device clock (touchedAt): age the entries on disk the way 200 idle days would
            QFile f(file());
            QVERIFY(f.open(QIODevice::ReadOnly));
            QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
            f.close();
            QJsonArray arr = root.value("positions").toArray();
            for (int i = 0; i < arr.size(); ++i) { QJsonObject o = arr.at(i).toObject(); o.insert("touchedAt", double(now - 200LL * 24 * 3600 * 1000)); arr[i] = o; }
            root.insert("positions", arr);
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
            f.write(QJsonDocument(root).toJson());
        }
        EbookPendingStore s(file());
        QVERIFY(!s.get("old").valid());
        QVERIFY(s.get("dirtyold").valid());                              // unsent positions are never forgotten
    }
    void anOldSavedAtDoesNotAgeAnAdoptedEntry()   // R3P-3: savedAt can be the server's time
    {
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        {
            EbookPendingStore s(file());
            s.put({"adopted", "epubcfi(/6/4!/1:1)", 0.1, -1, now - 200LL * 24 * 3600 * 1000, true});
            s.markSynced("adopted", "epubcfi(/6/4!/1:1)");
        }
        EbookPendingStore s(file());
        QVERIFY(s.get("adopted").valid());
    }
    void startLocationChoices()
    {
        using S = EbookPendingStore;
        const EbookPosition dirty{"a", "LOCAL", 0.3, -1, 5000, true};
        EbookPosition clean = dirty; clean.dirty = false;
        QCOMPARE(S::startLocation({}, "SERVER", 9000, true), QStringLiteral("SERVER"));       // nothing local
        QCOMPARE(S::startLocation(dirty, "SERVER", 0, false), QStringLiteral("LOCAL"));      // offline
        QCOMPARE(S::startLocation(dirty, "CACHED", 0, false), QStringLiteral("LOCAL"));      // offline beats a stale cache
        QCOMPARE(S::startLocation(dirty, "SERVER", 9000, true), QStringLiteral("SERVER"));   // another device read on later
        QCOMPARE(S::startLocation(dirty, "SERVER", 1000, true), QStringLiteral("LOCAL"));    // the server is older than our unsent one
        QCOMPARE(S::startLocation(dirty, "", 9000, true), QStringLiteral("LOCAL"));
        QCOMPARE(S::startLocation(clean, "SERVER", 1000, true), QStringLiteral("SERVER"));   // delivered: the server is the truth
        QCOMPARE(S::startLocation(clean, "", 0, true), QStringLiteral("LOCAL"));
        QCOMPARE(S::startLocation(clean, "CACHED", 0, false), QStringLiteral("LOCAL"));      // offline restart
        QCOMPARE(S::startLocation({}, "CACHED", 0, false), QStringLiteral("CACHED"));
    }
};

QTEST_MAIN(TstPending)
#include "tst_pending.moc"
