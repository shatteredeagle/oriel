// SPDX-License-Identifier: MIT
#include "fakes.h"
#include "platform/mediasessionbridge.h"
#include "playercontroller.h"
#include <QAudio>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace abp;
using namespace abptest;

namespace {
QUrl trackUrl(int i) { return QUrl(QStringLiteral("http://mock.invalid/audio/%1.m4a").arg(i)); }

// 3 files (600 s, 600 s, 300 s) and chapters that straddle the file boundary.
PlaybackSession makeSession(double start = 0, const QString &bookId = QStringLiteral("book1"))
{
    PlaybackSession s;
    s.sessionId = QStringLiteral("sess-") + bookId;
    s.bookId = bookId;
    s.title = QStringLiteral("A Long Book");
    s.author = QStringLiteral("An Author");
    s.narrator = QStringLiteral("A Narrator");
    s.coverUrl = QUrl(QStringLiteral("http://mock.invalid/cover"));
    s.durationSec = 1500;
    s.startSec = start;
    s.tracks = {{0, 0, 600, trackUrl(0), "audio/mp4"},
                {1, 600, 600, trackUrl(1), "audio/mp4"},
                {2, 1200, 300, trackUrl(2), "audio/mp4"}};
    s.chapters = {{0, "One", 0, 500}, {1, "Two", 500, 1100}, {2, "Three", 1100, 1500}};
    return s;
}

// Records what the bridge tells the OS; the test emits the OS-side requests.
struct FakeSession : IPlatformMediaSession {
    bool canNext = false, canPrev = false;
    bool start() override { return true; }
    void updateMetadata(const MediaMetadata &) override {}
    PlaybackStatus status = PlaybackStatus::Stopped;
    void updatePlayback(PlaybackStatus st, double) override { status = st; }
    void updatePosition(double) override {}
    void notifySeeked(double) override {}
    void setCapabilities(bool n, bool p) override { canNext = n; canPrev = p; }
};
} // namespace

class TstPlayer : public QObject {
    Q_OBJECT
    qint64 now = 1000;
    FakeBackend *be = nullptr;
    FakeOutput *out = nullptr;
    PlayerController *pc = nullptr;
    PlayerController::Options opts;

    void build(bool autoPlay = true)
    {
        be = new FakeBackend(this);
        out = new FakeOutput(this);
        for (int i = 0; i < 3; ++i) out->durations[trackUrl(i)] = i == 2 ? 300000 : 600000;
        opts = {};
        opts.tickIntervalMs = 0;
        opts.autoPlayOnLoad = autoPlay;
        opts.clock = [this] { return now; };
        pc = new PlayerController(be, out, opts, this);
    }
    void load(double start = 0)
    {
        pc->loadBook(QStringLiteral("book1"));
        emit be->sessionStarted(makeSession(start));
    }
    double totalListened() const
    {
        double t = 0;
        for (const auto &c : be->of(BackendCall::Sync)) t += c.listened;
        return t;
    }
    // Real-time simulation: one wall-clock second per step.
    void run(int seconds)
    {
        for (int i = 0; i < seconds; ++i) {
            now += 1000;
            out->advance(1000);
            pc->tick();
        }
    }

private slots:
    void init() { now = 1000; build(); }
    void cleanup() { delete pc; delete out; delete be; pc = nullptr; out = nullptr; be = nullptr; }

    void resumesFromSessionStart()
    {
        load(700);
        QVERIFY(pc->hasBook());
        QCOMPARE(pc->title(), QStringLiteral("A Long Book"));
        QCOMPARE(pc->positionSec(), 700.0);
        QCOMPARE(out->sources.last().first, trackUrl(1));
        QCOMPARE(out->sources.last().second, qint64(100000));   // 700 - 600
        QCOMPARE(pc->chapterIndex(), 1);
        QCOMPARE(pc->chapterTitle(), QStringLiteral("Two"));
        QCOMPARE(pc->chapterStartSec(), 500.0);
        QCOMPARE(pc->chapterEndSec(), 1100.0);
        QVERIFY(pc->playing());
        QVERIFY(out->playing);
    }

    // The real output reports position 0 when it is stopped or its source is replaced; that must neither
    // become the book position nor reach the final sync.
    void outputResetDoesNotClobberPosition()
    {
        out->zeroOnReset = true;
        load(700);
        pc->seek(1250);   // switches file
        QCOMPARE(pc->positionSec(), 1250.0);
        run(3);
        pc->stop();
        QCOMPARE(be->of(BackendCall::Close).size(), 1);
        QCOMPARE(be->of(BackendCall::Close).last().current, 1253.0);
    }

    // The server marker (docs/sync.md): drawn from 30 s apart, hidden again under 15 s, only for the loaded book, gone with the book.
    void serverMarkerIsShownFromThirtySecondsApartAndHidesUnderFifteen()
    {
        load(700);
        QSignalSpy changed(pc, &PlayerController::serverPositionChanged);
        QCOMPARE(pc->serverPositionSec(), -1.0);
        pc->setServerPosition(QStringLiteral("book1"), 715, QStringLiteral("Phone"));       // 15 s apart: not yet
        QCOMPARE(pc->serverPositionSec(), -1.0);
        QCOMPARE(changed.count(), 0);
        pc->setServerPosition(QStringLiteral("book1"), 1400, QStringLiteral("Phone"));
        QCOMPARE(pc->serverPositionSec(), 1400.0);
        QCOMPARE(pc->serverDevice(), QStringLiteral("Phone"));
        QCOMPARE(changed.count(), 1);
        pc->setServerPosition(QStringLiteral("book1"), 1400, QStringLiteral("Phone"));      // the same again: no new signal
        QCOMPARE(changed.count(), 1);
        pc->setServerPosition(QStringLiteral("other"), 1450);                                // another book's value is not drawn
        QCOMPARE(pc->serverPositionSec(), 1400.0);
        pc->seek(1390);                                                                       // within 15 s: hidden
        QCOMPARE(pc->serverPositionSec(), -1.0);
        pc->seek(1360);                                                                       // 40 s apart: back
        QCOMPARE(pc->serverPositionSec(), 1400.0);
        pc->seek(1380);                                                                       // 20 s: between the two limits, stays shown
        QCOMPARE(pc->serverPositionSec(), 1400.0);
        pc->setServerPosition(QStringLiteral("book1"), -1);                                  // cleared (the server holds ours now)
        QCOMPARE(pc->serverPositionSec(), -1.0);
        QVERIFY(pc->serverDevice().isEmpty());
        pc->setServerPosition(QStringLiteral("book1"), 1500);
        QCOMPARE(pc->serverPositionSec(), 1500.0);
        pc->stop();
        QCOMPARE(pc->serverPositionSec(), -1.0);                                              // no book, no marker
    }

    void crossTrackSeek()
    {
        load(10);
        QSignalSpy seeked(pc, &PlayerController::seeked);
        pc->seek(1250);   // file 3, 50 s in
        QCOMPARE(out->sources.last().first, trackUrl(2));
        QCOMPARE(out->sources.last().second, qint64(50000));
        QVERIFY(out->playing);
        QCOMPARE(pc->positionSec(), 1250.0);
        QCOMPARE(seeked.size(), 1);
        // back into file 1: another source switch
        pc->seek(599);
        QCOMPARE(out->sources.last().first, trackUrl(0));
        QCOMPARE(out->sources.last().second, qint64(599000));
        // inside the same file: plain seek, no reload
        const int nSources = out->sources.size();
        pc->seek(300);
        QCOMPARE(out->sources.size(), nSources);
        QCOMPARE(out->seeks.last(), qint64(300000));
        // clamped
        pc->seek(99999);
        QCOMPARE(pc->positionSec(), 1500.0);
        pc->seek(-5);
        QCOMPARE(pc->positionSec(), 0.0);
        // position events after a switch are absolute
        pc->seek(1250);
        out->advance(1000);
        QCOMPARE(pc->positionSec(), 1251.0);
    }

    void trackEndAdvancesAndPreloads()
    {
        load(590);
        run(6);   // 596 s: inside the preload window (5 s before 600)
        QVERIFY(out->preloads.contains(trackUrl(1)));
        QCOMPARE(out->preloads.size(), 1);
        run(5);   // crosses 600
        QCOMPARE(out->sources.last().first, trackUrl(1));
        QCOMPARE(out->sources.last().second, qint64(0));
        QVERIFY(out->playing);
        QVERIFY(pc->positionSec() >= 600.0);
        QVERIFY(pc->playing());
        run(2);
        QVERIFY(pc->positionSec() > 600.0);
    }

    void bookFinishedSyncsDuration()
    {
        load(1495);
        QSignalSpy fin(pc, &PlayerController::bookFinished);
        run(6);
        QCOMPARE(fin.size(), 1);
        QVERIFY(!pc->playing());
        QCOMPARE(pc->positionSec(), 1500.0);
        QCOMPARE(be->calls.last().current, 1500.0);
    }

    void chapterNavigation()
    {
        load(0);
        QCOMPARE(pc->chapterCount(), 3);
        QCOMPARE(pc->chapters()->rowCount(), 3);
        const auto idx = pc->chapters()->index(1, 0);
        const auto roles = pc->chapters()->roleNames();
        QCOMPARE(pc->chapters()->data(idx, roles.key("title")).toString(), QStringLiteral("Two"));
        QCOMPARE(pc->chapters()->data(idx, roles.key("startSec")).toDouble(), 500.0);
        QCOMPARE(pc->chapters()->data(idx, roles.key("endSec")).toDouble(), 1100.0);
        QCOMPARE(pc->chapters()->data(idx, roles.key("index")).toInt(), 1);

        pc->nextChapter();
        QCOMPARE(pc->positionSec(), 500.0);
        QCOMPARE(pc->chapterIndex(), 1);
        pc->nextChapter();
        QCOMPARE(pc->positionSec(), 1100.0);
        pc->nextChapter();                       // already last: no-op
        QCOMPARE(pc->positionSec(), 1100.0);
        QCOMPARE(pc->chapterIndex(), 2);

        pc->seek(1110);                          // >3 s in: restart this chapter
        pc->prevChapter();
        QCOMPARE(pc->positionSec(), 1100.0);
        pc->seek(1102);                          // <3 s in: go to the previous one
        pc->prevChapter();
        QCOMPARE(pc->positionSec(), 500.0);
        pc->seekToChapter(0);
        QCOMPARE(pc->positionSec(), 0.0);
        pc->prevChapter();                       // first chapter: stays at its start
        QCOMPARE(pc->positionSec(), 0.0);
        pc->seekToChapter(9);                    // out of range ignored
        QCOMPARE(pc->positionSec(), 0.0);

        // chapter follows normal playback
        pc->seek(498);
        QSignalSpy ch(pc, &PlayerController::chapterChanged);
        run(3);
        QCOMPARE(pc->chapterIndex(), 1);
        QVERIFY(ch.size() >= 1);
    }

    void chaptersSynthesisedWhenMissing()
    {
        pc->loadBook(QStringLiteral("book1"));
        auto s = makeSession();
        s.chapters.clear();
        emit be->sessionStarted(s);
        QCOMPARE(pc->chapterCount(), 1);
        QCOMPARE(pc->chapterEndSec(), 1500.0);
    }

    void rateIsClampedAndApplied()
    {
        load();
        pc->setRate(2.0);
        QCOMPARE(out->rate, 2.0);
        pc->setRate(9);
        QCOMPARE(pc->rate(), 3.0);
        pc->setRate(0.1);
        QCOMPARE(pc->rate(), 0.5);
        QCOMPARE(out->rate, 0.5);
    }

    void skipBackForward()
    {
        load(100);
        pc->skip(30);
        QCOMPARE(pc->positionSec(), 130.0);
        pc->skip(-15);
        QCOMPARE(pc->positionSec(), 115.0);
        pc->skip(-1000);
        QCOMPARE(pc->positionSec(), 0.0);
    }

    // ---- sync cadence and timeListened ------------------------------------

    void syncEveryFifteenSeconds()
    {
        load(0);
        run(14);
        QCOMPARE(be->of(BackendCall::Sync).size(), 0);
        run(1);
        auto syncs = be->of(BackendCall::Sync);
        QCOMPARE(syncs.size(), 1);
        QCOMPARE(syncs[0].id, QStringLiteral("sess-book1"));
        QCOMPARE(syncs[0].listened, 15.0);
        QCOMPARE(syncs[0].current, 15.0);
        run(15);
        syncs = be->of(BackendCall::Sync);
        QCOMPARE(syncs.size(), 2);
        QCOMPARE(syncs[1].listened, 15.0);
        QCOMPARE(syncs[1].current, 30.0);
        run(7);
        pc->pause();   // sync on pause carries the 7 s since the last one
        syncs = be->of(BackendCall::Sync);
        QCOMPARE(syncs.size(), 3);
        QCOMPARE(syncs[2].listened, 7.0);
        QCOMPARE(syncs[2].current, 37.0);
    }

    void pausedTimeIsNotListened()
    {
        load(0);
        run(5);
        pc->pause();
        be->calls.clear();
        run(100);                  // paused for 100 s: no cadence syncs, nothing accrues
        QCOMPARE(be->calls.size(), 0);
        pc->play();
        run(3);
        pc->pause();
        const auto s = be->of(BackendCall::Sync);
        QCOMPARE(s.size(), 1);
        QCOMPARE(s[0].listened, 3.0);
    }

    void listenedIsWallClockNotBookTime()
    {
        load(0);
        pc->setRate(2.0);
        run(10);
        pc->pause();
        const auto s = be->of(BackendCall::Sync);
        QCOMPARE(s.size(), 1);
        QCOMPARE(s[0].listened, 10.0);   // not 20
        QCOMPARE(s[0].current, 20.0);    // book time advanced at 2x
    }

    void bufferingIsNotListened()
    {
        load(0);
        run(4);
        emit out->bufferingChanged(true);
        QVERIFY(pc->buffering());
        run(6);
        emit out->bufferingChanged(false);
        run(2);
        pc->pause();
        QCOMPARE(be->of(BackendCall::Sync).last().listened, 6.0);
    }

    void seekAndRateChangeDoNotLoseTime()
    {
        load(0);
        run(3);
        pc->seek(200);   // sync on seek: 3 s listened, position is the NEW one
        auto s = be->of(BackendCall::Sync);
        QCOMPARE(s.size(), 1);
        QCOMPARE(s[0].listened, 3.0);
        QCOMPARE(s[0].current, 200.0);
        run(2);
        pc->setRate(1.5);
        run(2);
        pc->pause();
        s = be->of(BackendCall::Sync);
        QCOMPARE(s.last().listened, 4.0);
    }

    void stopClosesSessionWithRemainingTime()
    {
        load(50);
        run(8);
        pc->stop();
        QCOMPARE(be->of(BackendCall::Close).size(), 1);
        const auto c = be->of(BackendCall::Close)[0];
        QCOMPARE(c.listened, 8.0);
        QCOMPARE(c.current, 58.0);
        QVERIFY(!pc->hasBook());
        QVERIFY(!pc->playing());
        QVERIFY(out->stopped);
        be->calls.clear();
        run(40);
        pc->tick();
        QCOMPARE(be->calls.size(), 0);   // nothing after close
        pc->shutdown();                  // idempotent
        QCOMPARE(be->calls.size(), 0);
    }

    void destructorClosesSession()
    {
        load(5);
        run(2);
        delete pc;
        pc = nullptr;
        QCOMPARE(be->of(BackendCall::Close).size(), 1);
        QCOMPARE(be->of(BackendCall::Close)[0].listened, 2.0);
    }

    void loadingAnotherBookClosesTheFirst()
    {
        load(0);
        run(3);
        pc->loadBook(QStringLiteral("book2"));
        QCOMPARE(be->of(BackendCall::Close).size(), 1);
        QCOMPARE(be->of(BackendCall::Close)[0].id, QStringLiteral("sess-book1"));
        QVERIFY(pc->loading());
        emit be->sessionStarted(makeSession(0, QStringLiteral("book2")));
        QVERIFY(!pc->loading());
        QCOMPARE(pc->title(), QStringLiteral("A Long Book"));
        run(2);
        pc->pause();
        QCOMPARE(be->of(BackendCall::Sync).last().id, QStringLiteral("sess-book2"));
        QCOMPARE(be->of(BackendCall::Sync).last().listened, 2.0);   // no carry-over
    }

    // ---- volume -----------------------------------------------------------

    static double curve(double v)
    {
        return double(QAudio::convertVolume(float(v), QAudio::LogarithmicVolumeScale, QAudio::LinearVolumeScale));
    }

    void volumeDefaultsToFullAndIsClamped()
    {
        QCOMPARE(pc->volume(), 1.0);
        QVERIFY(!pc->muted());
        QSignalSpy spy(pc, &PlayerController::volumeChanged);
        pc->setVolume(-0.5);
        QCOMPARE(pc->volume(), 0.0);
        QCOMPARE(out->volume, 0.0);
        pc->setVolume(7);
        QCOMPARE(pc->volume(), 1.0);
        QCOMPARE(out->volume, 1.0);
        QCOMPARE(spy.count(), 2);
        pc->setVolume(1.0);                        // no change, no signal
        QCOMPARE(spy.count(), 2);
        pc->setVolume(qQNaN());
        QCOMPARE(pc->volume(), 1.0);
    }

    void volumeUsesAPerceptualCurve()
    {
        pc->setVolume(0.5);
        QCOMPARE(pc->volume(), 0.5);               // the slider stays linear
        QVERIFY(qAbs(out->volume - curve(0.5)) < 1e-6);
        QVERIFY(out->volume < 0.35 && out->volume > 0.15);   // mid-slider is well below half the gain
        pc->setVolume(0.8);
        QVERIFY(out->volume > curve(0.5));
    }

    void muteSilencesWithoutLosingTheVolume()
    {
        QSignalSpy spy(pc, &PlayerController::mutedChanged);
        pc->setVolume(0.6);
        pc->toggleMute();
        QVERIFY(pc->muted());
        QVERIFY(out->muted);
        QCOMPARE(pc->volume(), 0.6);
        QCOMPARE(spy.count(), 1);
        pc->toggleMute();
        QVERIFY(!pc->muted());
        QVERIFY(!out->muted);
        QCOMPARE(pc->volume(), 0.6);
        QCOMPARE(spy.count(), 2);
        // moving the volume up while muted unmutes (like every system mixer)
        pc->setMuted(true);
        pc->setVolume(0.7);
        QVERIFY(!pc->muted());
        QVERIFY(!out->muted);
    }

    void volumeAndMuteSurviveLoadingABook()
    {
        pc->setVolume(0.4);
        pc->setMuted(true);
        load(0);
        QVERIFY(qAbs(out->volume - curve(0.4)) < 1e-6);
        QVERIFY(out->muted);
    }

    // ---- playback settings the phone's Settings page applies in the core ----
    void headsetButtonsFollowTheMode()
    {
        FakeSession session;
        MediaSessionBridge bridge(pc, &session);
        QCOMPARE(pc->headsetMode(), QStringLiteral("chapter"));      // the desktop behaviour stays the built-in default
        load(600);
        emit session.nextRequested();
        QCOMPARE(pc->positionSec(), 1100.0);                         // chapter mode: next chapter
        emit session.previousRequested();
        QCOMPARE(pc->positionSec(), 500.0);                          // at a chapter start, previous goes to the one before
        pc->seek(600);
        QSignalSpy mode(pc, &PlayerController::headsetModeChanged);
        pc->setHeadsetMode("skip");
        pc->setHeadsetMode("skip");
        pc->setHeadsetMode("bogus");                                 // ignored
        QCOMPARE(mode.count(), 1);
        QCOMPARE(pc->headsetMode(), QStringLiteral("skip"));
        emit session.nextRequested();
        QCOMPARE(pc->positionSec(), 630.0);                          // skip mode: +30 s by default
        emit session.previousRequested();
        QCOMPARE(pc->positionSec(), 615.0);                          // -15 s
        pc->setSkipForwardSec(45);
        pc->setSkipBackSec(10);
        emit session.nextRequested();
        QCOMPARE(pc->positionSec(), 660.0);
        emit session.previousRequested();
        QCOMPARE(pc->positionSec(), 650.0);
        pc->seek(1490);                                              // last chapter: next still works as a skip
        QVERIFY(session.canNext);
        pc->setHeadsetMode("chapter");
        QVERIFY(!session.canNext);                                   // no next chapter any more
    }
    void pauseOnUnplugAndDefaultRate()
    {
        load(0);
        QVERIFY(pc->pauseOnUnplug());                                // on by default
        QVERIFY(pc->playing());
        pc->setPauseOnUnplug(false);
        pc->audioBecomingNoisy();
        QVERIFY(pc->playing());
        pc->setPauseOnUnplug(true);
        pc->audioBecomingNoisy();
        QVERIFY(!pc->playing());
        pc->audioBecomingNoisy();                                    // already paused: nothing
        QVERIFY(!pc->playing());

        QCOMPARE(pc->defaultRate(), 0.0);                            // off: the last used speed is kept
        pc->setRate(1.5);
        load(0);
        QCOMPARE(pc->rate(), 1.5);
        QSignalSpy rate(pc, &PlayerController::rateChanged);
        pc->setDefaultRate(1.25);
        load(0);
        QCOMPARE(pc->rate(), 1.25);                                  // a loaded book starts at the default
        QCOMPARE(out->rate, 1.25);
        QVERIFY(rate.count() >= 1);
        pc->setRate(2.0);
        QCOMPARE(pc->rate(), 2.0);                                   // changing it mid-book still works
    }
    void playbackSettingsPersist()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("s.ini"));
        {
            QSettings st(path, QSettings::IniFormat);
            pc->setSettings(&st);
            pc->setHeadsetMode("skip");
            pc->setSkipBackSec(20);
            pc->setSkipForwardSec(40);
            pc->setPauseOnUnplug(false);
            pc->setDefaultRate(1.75);
            st.sync();
        }
        cleanup();
        build();
        QSettings st(path, QSettings::IniFormat);
        pc->setSettings(&st);
        QCOMPARE(pc->headsetMode(), QStringLiteral("skip"));
        QCOMPARE(pc->skipBackSec(), 20);
        QCOMPARE(pc->skipForwardSec(), 40);
        QVERIFY(!pc->pauseOnUnplug());
        QCOMPARE(pc->defaultRate(), 1.75);
    }
    void headsetModeOptionIsTheStartDefault()
    {
        cleanup();
        be = new FakeBackend(this); out = new FakeOutput(this);
        opts = {}; opts.tickIntervalMs = 0; opts.headsetMode = "skip";
        pc = new PlayerController(be, out, opts, this);
        QCOMPARE(pc->headsetMode(), QStringLiteral("skip"));
    }

    void volumeAndMutePersist()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("s.ini"));
        {
            QSettings st(path, QSettings::IniFormat);
            pc->setSettings(&st);
            QCOMPARE(pc->volume(), 1.0);           // first run: full volume
            pc->setVolume(0.35);
            pc->setMuted(true);
            st.sync();
        }
        cleanup();
        build();
        QSettings st(path, QSettings::IniFormat);
        QSignalSpy vs(pc, &PlayerController::volumeChanged);
        QSignalSpy ms(pc, &PlayerController::mutedChanged);
        pc->setSettings(&st);
        QCOMPARE(pc->volume(), 0.35);
        QVERIFY(pc->muted());
        QCOMPARE(vs.count(), 1);
        QCOMPARE(ms.count(), 1);
        QVERIFY(qAbs(out->volume - curve(0.35)) < 1e-6);   // pushed to the output right away
        QVERIFY(out->muted);
    }

    void sleepFadeIsRelativeToTheUserVolume()
    {
        pc->setVolume(0.5);
        const double base = curve(0.5);
        load(0);
        pc->startSleep(1);
        run(30);
        QVERIFY(qAbs(out->volume - base) < 1e-6);  // not fading yet
        run(27);                                   // 3 s left of the 5 s fade: 0.6 of the user's gain
        QVERIFY(qAbs(out->volume - base * 0.6) < 0.02);
        QVERIFY(out->volume < base);
        pc->setVolume(1.0);                        // user moves the slider mid-fade: still scaled
        QVERIFY(out->volume > base * 0.5 && out->volume < 1.0);
        pc->setVolume(0.5);
        run(3);                                    // timer ran out and paused
        QVERIFY(!pc->playing());
        QCOMPARE(out->volume, base);               // exactly the user's volume again
        QCOMPARE(pc->volume(), 0.5);
    }

    void sleepCancelRestoresTheUserVolume()
    {
        pc->setVolume(0.25);
        const double base = curve(0.25);
        load(0);
        pc->startSleep(1);
        run(58);
        QVERIFY(out->volume < base);
        pc->cancelSleep();
        QCOMPARE(out->volume, base);
    }

    // ---- sleep timer ------------------------------------------------------

    void sleepMinutesFadesThenPauses()
    {
        load(0);
        pc->startSleep(1);
        QCOMPARE(pc->sleepRemainingSec(), 60);
        run(30);
        QCOMPARE(pc->sleepRemainingSec(), 30);
        QCOMPARE(out->volume, 1.0);
        run(27);                                   // 3 s left of a 5 s fade
        QCOMPARE(pc->sleepRemainingSec(), 3);
        QVERIFY(out->volume < 0.7 && out->volume > 0.5);
        run(2);
        QVERIFY(out->volume < 0.3);
        QVERIFY(pc->playing());
        run(1);
        QVERIFY(!pc->playing());
        QVERIFY(!out->playing);
        QCOMPARE(pc->sleepRemainingSec(), 0);
        QCOMPARE(out->volume, 1.0);                // restored for the next play
        // final sync on sleep-pause carried the listened time
        QCOMPARE(be->of(BackendCall::Sync).last().current, 60.0);
        pc->play();
        QVERIFY(out->playing);
    }

    void sleepCancelRestoresVolume()
    {
        load(0);
        pc->startSleep(1);
        run(57);
        QVERIFY(out->volume < 1.0);
        pc->cancelSleep();
        QCOMPARE(out->volume, 1.0);
        QCOMPARE(pc->sleepRemainingSec(), 0);
        run(10);
        QVERIFY(pc->playing());
    }

    void sleepEndOfChapterRateAware()
    {
        load(490);
        pc->setRate(2.0);
        pc->startSleepEndOfChapter();
        QCOMPARE(pc->sleepRemainingSec(), 5);      // 10 s of book at 2x
        run(3);
        QVERIFY(pc->playing());
        QCOMPARE(pc->sleepRemainingSec(), 2);
        QVERIFY(out->volume < 1.0);
        run(2);
        QVERIFY(!pc->playing());
        QCOMPARE(pc->positionSec(), 500.0);
        QCOMPARE(pc->chapterIndex(), 1);           // boundary reached
        QCOMPARE(out->volume, 1.0);
    }

    void sleepEndOfChapterFollowsTheChapterItStartedIn()
    {
        load(100);
        pc->startSleepEndOfChapter();
        pc->seek(480);                             // still chapter one
        QVERIFY(pc->sleepRemainingSec() >= 20);
        run(21);
        QVERIFY(!pc->playing());
        QCOMPARE(pc->positionSec(), 500.0);
    }

    // A stalled tick loop must not stretch the minutes timer: it is a deadline on the monotonic clock.
    void sleepMinutesIsAMonotonicDeadline()
    {
        load(0);
        pc->startSleep(1);
        now += 45000;                              // one 45 s stall, no ticks in between
        out->advance(45000);
        pc->tick();
        QCOMPARE(pc->sleepRemainingSec(), 15);
        now += 15000;
        out->advance(15000);
        pc->tick();
        QVERIFY(!pc->playing());
        QCOMPARE(pc->sleepRemainingSec(), 0);
    }

    // Audio that kept playing through a long stall is credited; a gap in which the position did not move (suspend) is not.
    void listeningAfterAStallFollowsThePlayedAudio()
    {
        load(0);
        run(2);
        now += 40000;
        out->advance(40000);                       // audio played 40 s while the loop stalled
        pc->tick();
        pc->pause();
        QCOMPARE(totalListened(), 42.0);
    }

    void suspendedGapIsNotListening()
    {
        load(0);
        run(2);
        now += 3600000;                            // the app was suspended for an hour: no audio moved
        pc->tick();
        pc->pause();
        QCOMPARE(totalListened(), 7.0);   // 2 s + the 5 s cap
    }

    void sleepEndOfChapterReanchorsOnSeekPast()
    {
        load(100);
        pc->startSleepEndOfChapter();
        pc->seek(700);                             // the user jumps into chapter two: that chapter is now the target
        QVERIFY(pc->playing());
        QVERIFY(pc->sleepRemainingSec() >= 399);
        pc->skip(-300);                            // and back into chapter one (400)
        QVERIFY(pc->playing());
        QVERIFY(pc->sleepRemainingSec() >= 99 && pc->sleepRemainingSec() <= 100);
        run(101);
        QVERIFY(!pc->playing());
        QCOMPARE(pc->positionSec(), 500.0);
    }

    void bookFinishedSetsFinishedUntilTheNextAction()
    {
        load(1495);
        QSignalSpy fin(pc, &PlayerController::finishedChanged);
        QVERIFY(!pc->finished());
        run(6);
        QVERIFY(pc->finished());
        QCOMPARE(fin.size(), 1);
        pc->play();                                // restarts from the top
        QVERIFY(!pc->finished());
    }

    void desktopSessionSeesTheEnd()
    {
        FakeSession session;
        MediaSessionBridge bridge(pc, &session);
        load(1495);
        QCOMPARE(session.status, PlaybackStatus::Playing);
        run(6);
        QCOMPARE(session.status, PlaybackStatus::Stopped);
    }

    // R3P-11: a stray Play from a headset or a car must not restart a finished book; the UI's play() does
    void aMediaButtonPlayDoesNotRestartAFinishedBook()
    {
        FakeSession session;
        MediaSessionBridge bridge(pc, &session);
        load(1495);
        run(6);
        QVERIFY(pc->finished());
        QVERIFY(pc->atEnd());
        emit session.playRequested();
        QVERIFY(!pc->playing());
        QVERIFY(pc->finished());
        QCOMPARE(pc->positionSec(), 1500.0);
        emit session.toggleRequested();
        QVERIFY(!pc->playing());
        pc->play();                                // an explicit "listen again"
        QVERIFY(pc->playing());
        QVERIFY(!pc->finished());
        QVERIFY(pc->positionSec() < 5.0);
    }

    // ---- errors and loading ----------------------------------------------

    void staleSessionIsClosed()
    {
        pc->loadBook(QStringLiteral("book2"));
        emit be->sessionStarted(makeSession(0, QStringLiteral("book1")));   // not what we asked for
        QVERIFY(!pc->hasBook());
        QCOMPARE(be->of(BackendCall::Close).size(), 1);
        QCOMPARE(be->of(BackendCall::Close)[0].id, QStringLiteral("sess-book1"));
        QVERIFY(pc->loading());
    }

    void sessionFailureSetsError()
    {
        pc->loadBook(QStringLiteral("book1"));
        emit be->sessionFailed(QStringLiteral("book1"), QStringLiteral("Server unreachable"));
        QCOMPARE(pc->error(), QStringLiteral("Server unreachable"));
        QVERIFY(!pc->loading());
        QVERIFY(!pc->hasBook());
    }

    void sessionWithoutTracksIsAnError()
    {
        pc->loadBook(QStringLiteral("book1"));
        auto s = makeSession();
        s.tracks.clear();
        emit be->sessionStarted(s);
        QVERIFY(!pc->error().isEmpty());
        QVERIFY(!pc->hasBook());
        QCOMPARE(be->of(BackendCall::Close).size(), 1);
    }

    void outputErrorPausesAndNeverLeaksTokens()
    {
        load(0);
        run(2);
        emit out->errorOccurred(QStringLiteral("Cannot open http://mock.invalid/a.m4a?token=SECRET123 (Bearer ABCDEF)"));
        QVERIFY(!pc->error().contains(QLatin1String("SECRET123")));
        QVERIFY(!pc->error().contains(QLatin1String("ABCDEF")));
        QVERIFY(pc->error().contains(QLatin1String("http://mock.invalid/a.m4a")));
        QVERIFY(!pc->playing());
        QCOMPARE(be->of(BackendCall::Sync).last().listened, 2.0);
        pc->play();
        QVERIFY(pc->error().isEmpty());
    }

    void noAutoPlayWhenDisabled()
    {
        cleanup();
        build(false);
        load(0);
        QVERIFY(!pc->playing());
        QVERIFY(!out->playing);
        pc->togglePlay();
        QVERIFY(out->playing);
        pc->togglePlay();
        QVERIFY(!out->playing);
    }

    void eqPresetIsPushedPersistedAndRestored()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("eq.ini"));
        QCOMPARE(pc->eqPreset(), QStringLiteral("off"));
        QCOMPARE(pc->eqPresets().size(), abp::eq::builtinPresets().size());
        QCOMPARE(pc->eqPresets().at(1).toMap().value(QStringLiteral("id")).toString(), QStringLiteral("car"));   // Car is second
        QSignalSpy spy(pc, &PlayerController::eqPresetChanged);
        {
            QSettings st(path, QSettings::IniFormat);
            pc->setSettings(&st);
            out->eqProfiles.clear();
            pc->setEqPreset(QStringLiteral("car"));
            QCOMPARE(pc->eqPreset(), QStringLiteral("car"));
            QCOMPARE(out->eqProfiles.size(), 1);
            QCOMPARE(out->eqProfiles.last().id, QStringLiteral("car"));
            const int n = spy.count();
            pc->setEqPreset(QStringLiteral("car"));              // no change, no push
            QCOMPARE(out->eqProfiles.size(), 1);
            QCOMPARE(spy.count(), n);
            pc->setEqPreset(QStringLiteral("no-such-preset"));   // unknown: Off
            QCOMPARE(pc->eqPreset(), QStringLiteral("off"));
            QVERIFY(out->eqProfiles.last().isOff());
            pc->setEqPreset(QStringLiteral("voice"));
            st.sync();
        }
        // A new controller and output (the service came back): the saved preset reaches the new output.
        cleanup();
        build(true);
        QSettings st(path, QSettings::IniFormat);
        pc->setSettings(&st);
        QCOMPARE(pc->eqPreset(), QStringLiteral("voice"));
        QVERIFY(!out->eqProfiles.isEmpty());
        QCOMPARE(out->eqProfiles.last().id, QStringLiteral("voice"));
        load(0);                                                 // a new book hands the profile over again
        QCOMPARE(out->eqProfiles.last().id, QStringLiteral("voice"));
    }
};

QTEST_GUILESS_MAIN(TstPlayer)
#include "tst_player.moc"
