// SPDX-License-Identifier: MIT
// Integration (macOS host, same AVFoundation as iOS): PlayerController + AvPlayerAudioOutput (AVPlayer) over
// ffmpeg-generated multi-file media. Skips (does not fail) on machines with no
// audio device or ffmpeg, e.g. a headless CI box (the binary then exits 77: ctest shows "Skipped"). With a device and
// media, a player error or a position that never moves FAILS.
#include "fakes.h"
#include "mediafixture.h"
#include "playercontroller.h"
#include "platform/ios/avplayeroutput.h"
#include <QAudioDevice>
#include <QMediaDevices>
#include <QSignalSpy>
#include <QtTest>

using namespace abp;
using namespace abptest;

class TstAvPlayerOutput : public QObject {
    Q_OBJECT
    QVector<MediaFile> media;

    PlaybackSession session(const QString &id = QStringLiteral("real"))
    {
        PlaybackSession s;
        s.sessionId = QStringLiteral("sess-") + id;
        s.bookId = id;
        s.title = QStringLiteral("Generated");
        double off = 0;
        int i = 0;
        for (const auto &m : media) {
            s.tracks.append({i, off, m.sec, m.url(), "audio/mp4"});
            s.chapters.append({i, QStringLiteral("Part %1").arg(i + 1), off, off + m.sec});
            off += m.sec;
            ++i;
        }
        s.durationSec = off;
        return s;
    }

private slots:
    void initTestCase()
    {
        QString why;
        media = generateMedia(&why);
        if (media.isEmpty()) { g_wholeBinarySkipped = true; QSKIP(qPrintable(why)); }
        // No output device (a hosted runner): nothing here can play, and the binary shows as Skipped, not Passed.
        if (QMediaDevices::audioOutputs().isEmpty()) { g_wholeBinarySkipped = true; QSKIP("no audio output device"); }
    }

    void fixtureMatchesDeclaredDurations()
    {
        for (const auto &m : media) {
            const double d = probeSeconds(m.path);
            QVERIFY2(d > 0, "ffprobe not available or failed");
            QVERIFY2(qAbs(d - m.sec) < 0.15, qPrintable(QStringLiteral("%1: %2 vs %3").arg(m.path).arg(d).arg(m.sec)));
        }
    }

    void playsAcrossFilesGaplessly()
    {
        FakeBackend be;
        AvPlayerAudioOutput out;
        PlayerController::Options o;
        o.syncIntervalMs = 1000;
        PlayerController pc(&be, &out, o);
        pc.setRate(3.0);   // 8 s of audio in ~3 s
        QSignalSpy fin(&pc, &PlayerController::bookFinished);
        QSignalSpy chap(&pc, &PlayerController::chapterChanged);
        pc.loadBook(QStringLiteral("real"));
        emit be.sessionStarted(session());

        // A device and media exist, so the player must play: an error or a position that never moves is the regression
        // this test is for, not a reason to skip.
        QTest::qWait(1500);
        QVERIFY2(pc.error().isEmpty(), qPrintable("player error: " + pc.error()));
        QVERIFY2(pc.positionSec() > 0.0, "position never moved in 1.5 s although a device and media exist");

        QTRY_VERIFY_WITH_TIMEOUT(fin.size() == 1, 15000);
        QCOMPARE(pc.positionSec(), 8.0);
        QVERIFY(pc.chapterIndex() == 2);
        QVERIFY2(chap.size() >= 2, "crossed two file boundaries");
        QVERIFY(!be.of(BackendCall::Sync).isEmpty());
        QCOMPARE(be.of(BackendCall::Sync).last().current, 8.0);
        // listened is wall clock: ~8 s of book at 3x is far less than 8 s of wall time
        double listened = 0;
        for (const auto &c : be.of(BackendCall::Sync)) listened += c.listened;
        QVERIFY2(listened > 1.5 && listened < 6.5, qPrintable(QString::number(listened)));
    }

    void seekAcrossFilesWithRealPlayer()
    {
        FakeBackend be;
        AvPlayerAudioOutput out;
        PlayerController::Options o;
        o.autoPlayOnLoad = false;
        PlayerController pc(&be, &out, o);
        pc.loadBook(QStringLiteral("real"));
        emit be.sessionStarted(session());
        pc.seek(4.0);   // 1 s into part2
        QCOMPARE(pc.chapterIndex(), 1);
        pc.play();
        QTest::qWait(1200);
        QVERIFY2(pc.error().isEmpty(), qPrintable("player error: " + pc.error()));
        QTRY_VERIFY_WITH_TIMEOUT(pc.positionSec() > 4.3, 5000);
        QVERIFY(pc.chapterIndex() >= 1);
        pc.stop();
        QCOMPARE(be.of(BackendCall::Close).size(), 1);
    }
};

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    TstAvPlayerOutput tc;
    return runSkipAware(&tc, argc, argv);
}
#include "tst_avplayeroutput.moc"
