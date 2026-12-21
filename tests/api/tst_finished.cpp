// SPDX-License-Identifier: MIT
// "Mark as finished / not finished" (docs/sync.md): the queue file, the model's optimistic change and plan, the "Not finished"
// filter, and the PATCH the client sends (mock server; nothing here ever touches a real Audiobookshelf).
#include "abs_client.h"
#include "finished_marks.h"
#include "library_model.h"
#include "mock_server.h"
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace abp;

static BookSummary bk(const char *id, double dur, double prog, bool fin, const char *ebookItem = "", double eprog = 0)
{
    BookSummary b;
    b.bookId = id; b.title = id; b.durationSec = dur; b.progress = prog; b.isFinished = fin;
    if (*ebookItem) { b.ebookFormat = "epub"; b.ebookItemId = ebookItem; b.ebookProgress = eprog; }
    return b;
}

class TstFinished : public QObject {
    Q_OBJECT
private slots:
    // ---- the queue file
    void marksSurviveARestartAndOweEveryTarget()
    {
        QTemporaryDir dir;
        const QString f = dir.filePath("finished-marks.json");
        {
            FinishedMarks m(f);
            FinishedMark x;
            x.id = "a"; x.audioId = "a"; x.ebookId = "a-ebook"; x.finished = true; x.positionSec = 100; x.durationSec = 100; x.ebookFraction = 1; x.setAt = 5;
            m.put(x);
            QCOMPARE(m.get("a").owed, (QStringList{"a", "a-ebook"}));
            m.delivered("a", "a", 10);
            QVERIFY(m.get("a").dirty);                      // the ebook item is still owed
        }
        FinishedMarks again(f);
        QCOMPARE(again.dirtyIds(), QStringList{"a"});
        QCOMPARE(again.get("a").owed, QStringList{"a-ebook"});
        QCOMPARE(again.get("a").positionSec, 100.0);
        again.delivered("a", "a-ebook", 20);
        QVERIFY(again.dirtyIds().isEmpty());
        FinishedMarks third(f);
        QCOMPARE(third.size(), 0);                          // a delivered mark is not kept across runs
    }
    void aMarkGuardsItsBookUntilDeliveredPlusAGracePeriod()
    {
        QTemporaryDir dir;
        FinishedMarks m(dir.filePath("f.json"));
        FinishedMark x;
        x.id = "a"; x.audioId = "a"; x.ebookId = "e"; x.finished = true; x.positionSec = 1; x.durationSec = 1; x.setAt = 1;
        m.put(x);
        QVERIFY(m.guarding("a", 1000).valid());
        QVERIFY(m.guarding("e", 1000).valid());             // the companion ebook item too
        QVERIFY(!m.guarding("other", 1000).valid());
        m.delivered("a", "a", 1000);
        m.delivered("a", "e", 1000);
        QVERIFY(m.guarding("a", 1000 + FinishedMarks::kGraceMs - 1).valid());
        QVERIFY(!m.guarding("a", 1000 + FinishedMarks::kGraceMs + 1).valid());
    }
    void anInvalidMarkIsNotStored()
    {
        QTemporaryDir dir;
        FinishedMarks m(dir.filePath("f.json"));
        FinishedMark x;
        x.id = "a";                                         // no item to change
        m.put(x);
        QCOMPARE(m.size(), 0);
    }

    // ---- the model
    void finishingSetsProgressToOneAndTheFlag()
    {
        LibraryModel m;
        m.setBooks({bk("a", 1000, 0.4, false)});
        QSignalSpy req(&m, &LibraryModel::finishedRequested);
        m.markFinished("a", true);
        QCOMPARE(req.count(), 1);
        const QVariantMap plan = req.at(0).at(2).toMap();
        QCOMPARE(plan.value("positionSec").toDouble(), 1000.0);
        QCOMPARE(plan.value("ebookFraction").toDouble(), -1.0);   // no ebook: untouched
        QVERIFY(m.index(0, 0).data(LibraryModel::IsFinishedRole).toBool());
        QCOMPARE(m.index(0, 0).data(LibraryModel::ProgressRole).toDouble(), 1.0);
    }
    void notFinishedRestoresWhatTheMarkReplaced()
    {
        LibraryModel m;
        m.setBooks({bk("a", 1000, 0.4, false, "a-e", 0.25)});
        m.markFinished("a", true);
        QCOMPARE(m.allBooks().at(0).ebookProgress, 1.0);
        QSignalSpy req(&m, &LibraryModel::finishedRequested);
        m.markFinished("a", false);
        const QVariantMap plan = req.at(0).at(2).toMap();
        QCOMPARE(plan.value("positionSec").toDouble(), 400.0);
        QCOMPARE(plan.value("ebookFraction").toDouble(), 0.25);
        QVERIFY(!m.allBooks().at(0).isFinished);
        QCOMPARE(m.allBooks().at(0).progress, 0.4);
        QCOMPARE(m.allBooks().at(0).ebookProgress, 0.25);
    }
    void notFinishedOnABookAtTheEndStartsFromTheBeginning()
    {
        LibraryModel m;
        m.setBooks({bk("a", 1000, 1.0, true)});
        QSignalSpy req(&m, &LibraryModel::finishedRequested);
        m.markFinished("a", false);
        QCOMPARE(req.at(0).at(2).toMap().value("positionSec").toDouble(), 0.0);
        QCOMPARE(m.allBooks().at(0).progress, 0.0);
    }
    void anEbookOnlyEntryTracksReadingProgress()
    {
        LibraryModel m;
        BookSummary e = bk("e", 0, 0.3, false, "e", 0.3);
        e.hasAudio = false;
        m.setBooks({e});
        QSignalSpy req(&m, &LibraryModel::finishedRequested);
        m.markFinished("e", true);
        const QVariantMap plan = req.at(0).at(2).toMap();
        QCOMPARE(plan.value("positionSec").toDouble(), -1.0);
        QCOMPARE(plan.value("ebookFraction").toDouble(), 1.0);
        QCOMPARE(m.allBooks().at(0).progress, 1.0);
        m.markFinished("e", false);
        QCOMPARE(m.allBooks().at(0).progress, 0.3);
    }
    void anItemIdOfTheMergedEbookResolvesToItsEntry()
    {
        LibraryModel m;
        m.setBooks({bk("a", 1000, 0, false, "a-e"), bk("b", 500, 0, false)});
        QCOMPARE(m.entryOf("a-e"), QStringLiteral("a"));
        QCOMPARE(m.entryOf("b"), QStringLiteral("b"));
        QCOMPARE(m.entryOf("nope"), QString());
        m.markFinished("a-e", true);                        // the reader knows only the ebook item
        QVERIFY(m.isFinishedBook("a"));
        QVERIFY(m.isFinishedBook("a-e"));
        QVERIFY(!m.isFinishedBook("b"));
        QSignalSpy req(&m, &LibraryModel::finishedRequested);
        m.markFinished("unknown", true);
        QCOMPARE(req.count(), 0);
    }
    void theNotFinishedFilterAndTheFinishedFilterFollowAMark()
    {
        LibraryModel m;
        m.setBooks({bk("a", 1000, 1, true), bk("b", 1000, 0.5, false), bk("c", 1000, 0, false)});
        m.setFilter(LibraryModel::FilterNotFinished);
        QCOMPARE(m.rowCount(), 2);
        m.setFilter(LibraryModel::FilterFinished);
        QCOMPARE(m.rowCount(), 1);
        m.markFinished("b", true);
        QCOMPARE(m.rowCount(), 2);                          // the view follows at once
        m.markFinished("a", false);
        QCOMPARE(m.rowCount(), 1);
        m.setFilter(LibraryModel::FilterInProgress);
        QCOMPARE(m.rowCount(), 0);                          // "a" restarted from 0 is not in progress, "b" is finished
        m.setFilter(LibraryModel::FilterAll);
    }

    // ---- the request
    void patchFinishedSendsTheFlagAndThePositionToHold()
    {
        MockAbs srv;
        AbsClient c;
        c.setServerUrl(srv.url());
        c.setToken(QString::fromLatin1(MockAbs::kToken));
        QSignalSpy ok(&c, &AbsClient::finishedDelivered);
        c.patchFinished("item1", true, 500, 500, -1);
        QTRY_COMPARE(ok.count(), 1);
        const QJsonObject b = srv.last().json();
        QCOMPARE(srv.last().path, QByteArray("/api/me/progress/item1"));
        QCOMPARE(b.value("isFinished").toBool(), true);
        QCOMPARE(b.value("currentTime").toDouble(), 500.0);
        QCOMPARE(b.value("progress").toDouble(), 1.0);
        QVERIFY(!b.contains("ebookProgress"));
        c.patchFinished("item2", false, -1, 0, 0.25);       // ebook only: no audio fields
        QTRY_COMPARE(ok.count(), 2);
        const QJsonObject e = srv.last().json();
        QCOMPARE(e.value("isFinished").toBool(), false);
        QCOMPARE(e.value("ebookProgress").toDouble(), 0.25);
        QVERIFY(!e.contains("currentTime"));
    }
    void aFailedPatchSaysWhetherToRetry()
    {
        MockAbs srv;
        AbsClient c;
        c.setServerUrl(srv.url());
        c.setToken(QString::fromLatin1(MockAbs::kToken));
        QSignalSpy bad(&c, &AbsClient::finishedFailed);
        srv.forceStatus = 503;
        c.patchFinished("x", true, 1, 1, -1);
        QTRY_COMPARE(bad.count(), 1);
        QCOMPARE(bad.at(0).at(1).toBool(), true);            // server trouble: keep the mark queued
        srv.forceStatus = 404;
        c.patchFinished("x", true, 1, 1, -1);
        QTRY_COMPARE(bad.count(), 2);
        QCOMPARE(bad.at(1).at(1).toBool(), false);           // the item is gone: drop it
    }
};

QTEST_MAIN(TstFinished)
#include "tst_finished.moc"
