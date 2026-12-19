// SPDX-License-Identifier: MIT
// Which format moved last (continue between listening and reading): the pure decision and the movement history behind it.
#include "cross_format.h"
#include <QTemporaryDir>
#include <QtTest>

using namespace abp;

namespace {
constexpr qint64 kMin = 60 * 1000;
CrossEntry entry(double audioSec, qint64 audioAt, const QString &cfi, qint64 ebookAt)
{
    CrossEntry e;
    e.id = "book";
    e.audioSeen = audioSec;
    e.audioMovedAt = audioAt;
    e.ebookSeen = cfi;
    e.ebookMovedAt = ebookAt;
    return e;
}
const QString kCfi = QStringLiteral("epubcfi(/6/14!/4/2/4/1:17)");
}

class TstCrossFormat : public QObject {
    Q_OBJECT
private slots:
    void audioNewerWins()
    {
        const CrossResult r = CrossFormatPosition::decide(entry(3600, 100 * kMin, kCfi, 50 * kMin));
        QCOMPARE(r.winner, Format::Audio);
        QVERIFY(r.convert);
        QCOMPARE(r.marginMs, 50 * kMin);
        QCOMPARE(r.audioSec, 3600.0);
        QCOMPARE(r.ebookLocation, kCfi);
        QCOMPARE(r.reason, QString("audio-newer"));
    }
    void ebookNewerWins()
    {
        const CrossResult r = CrossFormatPosition::decide(entry(3600, 10 * kMin, kCfi, 100 * kMin));
        QCOMPARE(r.winner, Format::Ebook);
        QVERIFY(r.convert);
        QCOMPARE(r.marginMs, 90 * kMin);
        QCOMPARE(r.ebookLocation, kCfi);
    }
    void onlyOneFormatHasProgress()
    {
        CrossResult r = CrossFormatPosition::decide(entry(3600, 10 * kMin, {}, 0));
        QCOMPARE(r.winner, Format::Audio);
        QVERIFY(r.convert);
        QCOMPARE(r.marginMs, qint64(-1));
        r = CrossFormatPosition::decide(entry(-1, 0, kCfi, 10 * kMin));
        QCOMPARE(r.winner, Format::Ebook);
        QVERIFY(r.convert);
        r = CrossFormatPosition::decide(entry(0.5, 10 * kMin, {}, 0));   // half a second is "never played"
        QCOMPARE(r.winner, Format::None);
        QVERIFY(!r.convert);
        QCOMPARE(r.reason, QString("no-progress"));
    }
    void withoutAWordMapEachKeepsItsOwn()
    {
        const CrossResult r = CrossFormatPosition::decide(entry(3600, 100 * kMin, kCfi, 50 * kMin), /*wordMap*/ false);
        QCOMPARE(r.winner, Format::Audio);   // still the most recent, but nothing is converted
        QVERIFY(!r.convert);
        QCOMPARE(r.reason, QString("no-word-map"));
    }
    void nearSimultaneousMovesKeepEachOwn()
    {
        CrossResult r = CrossFormatPosition::decide(entry(3600, 100 * kMin, kCfi, 100 * kMin - 29 * 1000));
        QCOMPARE(r.winner, Format::None);
        QVERIFY(!r.convert);
        QCOMPARE(r.reason, QString("near-simultaneous"));
        r = CrossFormatPosition::decide(entry(3600, 100 * kMin, kCfi, 100 * kMin - 31 * 1000));   // just outside the window
        QCOMPARE(r.winner, Format::Audio);
        QVERIFY(r.convert);
    }
    void aFinishedWinnerDoesNotDragTheOtherToTheEnd()
    {
        CrossEntry e = entry(3600, 100 * kMin, kCfi, 50 * kMin);
        e.audioFinished = true;
        CrossResult r = CrossFormatPosition::decide(e);
        QCOMPARE(r.winner, Format::Audio);
        QVERIFY(!r.convert);
        QCOMPARE(r.reason, QString("winner-finished"));
        e.ebookFinished = true;                       // both finished: they agree on "the end"
        QVERIFY(CrossFormatPosition::decide(e).convert);
        e.audioFinished = false;                      // an unfinished winner over a finished other still converts
        e.ebookFinished = true;
        QVERIFY(CrossFormatPosition::decide(e).convert);
    }
    void aDeclinedAdoptionIsNotOfferedAgainUntilTheFormatMoves()
    {
        CrossEntry e = entry(3600, 100 * kMin, kCfi, 50 * kMin);
        e.declined = Format::Audio;
        e.declinedAt = 100 * kMin;
        CrossResult r = CrossFormatPosition::decide(e);
        QVERIFY(!r.convert);
        QCOMPARE(r.reason, QString("declined"));
        e.audioMovedAt = 120 * kMin;                  // listened on: a new offer
        QVERIFY(CrossFormatPosition::decide(e).convert);
    }

    // ------------------------------------------------------------ the history (baseline rule)
    void aRepeatedPositionIsNotAMove()
    {
        QTemporaryDir d;
        CrossFormatStore s(d.filePath("x.json"));
        QVERIFY(s.observeAudio("b", 1000, 5 * kMin, false));       // first sight
        QVERIFY(!s.observeAudio("b", 1000.4, 90 * kMin, false));   // the server bumped lastUpdate, the position did not move
        QCOMPARE(s.get("b").audioMovedAt, 5 * kMin);
        QVERIFY(s.observeAudio("b", 1500, 120 * kMin, false));     // a real move
        QCOMPARE(s.get("b").audioMovedAt, 120 * kMin);
        QVERIFY(s.observeEbook("b", kCfi, 7 * kMin, false));
        QVERIFY(!s.observeEbook("b", kCfi, 200 * kMin, false));    // same place, newer lastUpdate: still 7 min
        QCOMPARE(s.get("b").ebookMovedAt, 7 * kMin);
        // so an unrelated bump of the ebook row does not make it the winner
        const CrossResult r = CrossFormatPosition::decide(s.get("b"));
        QCOMPARE(r.winner, Format::Audio);
    }
    void aPositionOfZeroIsNeverAMove()
    {
        QTemporaryDir d;
        CrossFormatStore s(d.filePath("x.json"));
        QVERIFY(!s.observeAudio("b", 0, 5 * kMin, false));
        QVERIFY(!s.get("b").hasAudio());
    }
    void declineIsRememberedAndSurvivesARestart()
    {
        QTemporaryDir d;
        const qint64 t0 = QDateTime::currentMSecsSinceEpoch() - 200 * kMin;   // (entries older than half a year are not kept)
        {
            CrossFormatStore s(d.filePath("x.json"));
            s.observeAudio("b", 3600, t0 + 100 * kMin, false);
            s.observeEbook("b", kCfi, t0 + 50 * kMin, false);
            QVERIFY(CrossFormatPosition::decide(s.get("b")).convert);
            s.decline("b", Format::Audio);
        }
        CrossFormatStore again(d.filePath("x.json"));
        QCOMPARE(again.get("b").audioSeen, 3600.0);
        QVERIFY(!CrossFormatPosition::decide(again.get("b")).convert);
        again.observeAudio("b", 3700, t0 + 130 * kMin, false);          // listened on
        QVERIFY(CrossFormatPosition::decide(again.get("b")).convert);
    }
    void finishedFlagsAreTracked()
    {
        QTemporaryDir d;
        CrossFormatStore s(d.filePath("x.json"));
        s.observeAudio("b", 5000, 10 * kMin, false);
        QVERIFY(s.observeAudio("b", 5000, 20 * kMin, true));
        QVERIFY(s.get("b").audioFinished);
        QCOMPARE(s.get("b").audioMovedAt, 20 * kMin);
    }
};

QTEST_GUILESS_MAIN(TstCrossFormat)
#include "tst_cross_format.moc"
