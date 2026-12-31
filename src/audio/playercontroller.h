// SPDX-License-Identifier: MIT
// PlayerController: the playback engine behind the transport bar.
//
// Position model: everything public is an ABSOLUTE position in the whole book.
// The output only knows per-file positions; the controller maps between them
// using AudioTrack::startOffsetSec.
//
// Time accounting (ABS semantics): timeListened sent with a sync is the
// wall-clock time spent actually playing since the previous sync. It is NOT
// scaled by the playback rate: at 2x, 10 s of listening advances currentTime by
// 20 s but timeListened is 10. Paused and buffering time is not counted.
//
// Everything time-driven (sync cadence, sleep timer, fade, accounting) runs from
// tick(), driven by a QTimer in production and called by hand with an injected
// clock in tests.
#pragma once
#include "api/types.h"
#include "api/bookmark_model.h"
#include "api/chapter_model.h"
#include "audiooutput.h"
#include <QAbstractItemModel>
#include <QPointer>
#include <QSettings>
#include <QVariantList>
#include <QUrl>
#include <functional>

class QTimer;

namespace abp {

class AbsClient;

class PlayerController : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool hasBook READ hasBook NOTIFY hasBookChanged)
    Q_PROPERTY(QString title READ title NOTIFY metadataChanged)
    Q_PROPERTY(QString author READ author NOTIFY metadataChanged)
    Q_PROPERTY(QString narrator READ narrator NOTIFY metadataChanged)
    Q_PROPERTY(QUrl coverUrl READ coverUrl NOTIFY metadataChanged)
    Q_PROPERTY(QString chapterTitle READ chapterTitle NOTIFY chapterChanged)
    Q_PROPERTY(int chapterIndex READ chapterIndex NOTIFY chapterChanged)
    Q_PROPERTY(int chapterCount READ chapterCount NOTIFY chaptersChanged)
    Q_PROPERTY(double positionSec READ positionSec NOTIFY positionChanged)
    Q_PROPERTY(double durationSec READ durationSec NOTIFY durationChanged)
    Q_PROPERTY(double chapterStartSec READ chapterStartSec NOTIFY chapterChanged)
    Q_PROPERTY(double chapterEndSec READ chapterEndSec NOTIFY chapterChanged)
    Q_PROPERTY(double rate READ rate NOTIFY rateChanged)
    // User volume, 0..1, a linear slider position. The output gets it through a perceptual
    // (logarithmic) curve, so half the slider sounds about half as loud. Remembered in the settings.
    Q_PROPERTY(double volume READ volume WRITE setVolume NOTIFY volumeChanged)
    // Audiobook EQ (docs/eq.md): the id of the selected preset ("off", "car", ...), remembered under player/eqPreset. The
    // output applies it where it can (Android today); eqPresets lists id, name and description for the pickers.
    Q_PROPERTY(QString eqPreset READ eqPreset WRITE setEqPreset NOTIFY eqPresetChanged)
    Q_PROPERTY(QVariantList eqPresets READ eqPresets CONSTANT)
    // False when the output has no EQ (desktop, iOS for now): the UI hides the Sound settings then.
    Q_PROPERTY(bool eqSupported READ eqSupported CONSTANT)
    Q_PROPERTY(bool muted READ muted WRITE setMuted NOTIFY mutedChanged)
    Q_PROPERTY(bool playing READ playing NOTIFY playingChanged)
    Q_PROPERTY(bool buffering READ buffering NOTIFY bufferingChanged)
    // True from the moment the book played to its very end until the user loads, seeks or plays something else. QML: with
    // library.nextInSeries(player.bookId) it can offer the next book in the series.
    Q_PROPERTY(bool finished READ finished NOTIFY finishedChanged)
    Q_PROPERTY(int sleepRemainingSec READ sleepRemainingSec NOTIFY sleepChanged)
    Q_PROPERTY(QAbstractItemModel *chapters READ chapters CONSTANT)
    // Additions beyond SPEC.md (allowed: lanes may add):
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(QString notice READ notice NOTIFY noticeChanged)             // a one-line, transient message ("Position updated from ...")
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    // Id of the loaded book ("" when none), for "now playing" marks and reopening without a reload.
    Q_PROPERTY(QString bookId READ bookId NOTIFY bookIdChanged)
    // Where the server holds this book when that is not where this device is (docs/sync.md "The server marker"): seconds, or -1
    // when unknown, close to the position here (hysteresis: drawn from 30 s apart, hidden again under 15 s) or when this device's
    // unsynced position is the newer one. serverDevice: the other device's name, empty when the server did not say.
    Q_PROPERTY(double serverPositionSec READ serverPositionSec NOTIFY serverPositionChanged)
    Q_PROPERTY(QString serverDevice READ serverDevice NOTIFY serverPositionChanged)
    // Bookmarks of the loaded book (roles title, timeSec, createdAt; get(row) like a ListModel).
    // Null until setBookmarkClient() is called.
    Q_PROPERTY(QAbstractItemModel *bookmarks READ bookmarks CONSTANT)
    // Last minutes value passed to startSleep(); remembered in the settings given to setSettings().
    Q_PROPERTY(int defaultSleepMinutes READ defaultSleepMinutes WRITE setDefaultSleepMinutes NOTIFY defaultSleepMinutesChanged)
    // Playback settings applied in the core (the phone's Settings page sets them over the IPC; each is remembered under "player/"):
    // headsetMode "skip" | "chapter": what the next/previous media buttons (headset, car, MPRIS) do, skip by skipForwardSec /
    // skipBackSec or go to the next / previous chapter. Built-in default "chapter" (the desktop behaviour); the Android
    // service core starts with "skip" (Options::headsetMode).
    Q_PROPERTY(QString headsetMode READ headsetMode WRITE setHeadsetMode NOTIFY headsetModeChanged)
    Q_PROPERTY(int skipBackSec READ skipBackSec WRITE setSkipBackSec NOTIFY skipSecondsChanged)
    Q_PROPERTY(int skipForwardSec READ skipForwardSec WRITE setSkipForwardSec NOTIFY skipSecondsChanged)
    // Pause when the audio route turns noisy (headphones pulled, Bluetooth gone): the audio output calls audioBecomingNoisy().
    Q_PROPERTY(bool pauseOnUnplug READ pauseOnUnplug WRITE setPauseOnUnplug NOTIFY pauseOnUnplugChanged)
    // The speed a book starts at when it is loaded; 0 (the default) keeps the last used speed.
    Q_PROPERTY(double defaultRate READ defaultRate WRITE setDefaultRate NOTIFY defaultRateChanged)

public:
    struct Options {
        int syncIntervalMs = 15000;
        int tickIntervalMs = 250;     // 0: no internal timer, call tick() yourself
        double fadeSec = 5.0;         // sleep timer fade-out length
        double prevChapterRestartSec = 3.0;
        bool autoPlayOnLoad = true;
        double preloadLeadSec = 5.0;  // warm up the next file this early
        std::function<qint64()> clock; // monotonic ms; default steady_clock
        QString headsetMode = QStringLiteral("chapter");   // "skip" | "chapter" until the settings say otherwise
    };

    PlayerController(IPlaybackBackend *backend, IAudioOutput *output,
                     const Options &opts, QObject *parent = nullptr);
    PlayerController(IPlaybackBackend *backend, IAudioOutput *output, QObject *parent = nullptr);
    ~PlayerController() override;

    bool hasBook() const { return hasSession_; }
    QString title() const { return session_.title; }
    QString author() const { return session_.author; }
    QString narrator() const { return session_.narrator; }
    QUrl coverUrl() const { return session_.coverUrl; }
    QString chapterTitle() const;
    int chapterIndex() const { return chapterIdx_; }
    int chapterCount() const { return hasSession_ ? int(chapters_.size()) : 0; }
    double positionSec() const { return positionSec_; }
    double durationSec() const { return session_.durationSec; }
    double chapterStartSec() const;
    double chapterEndSec() const;
    double rate() const { return rate_; }
    double volume() const { return volume_; }
    QString eqPreset() const { return eqPreset_; }
    void setEqPreset(const QString &id);                  // an unknown id selects Off
    QVariantList eqPresets() const;
    bool eqSupported() const { return out_ && out_->supportsEq(); }
    bool muted() const { return muted_; }
    bool playing() const { return wantPlay_; }
    bool buffering() const { return buffering_; }
    bool finished() const { return finished_; }
    int sleepRemainingSec() const { return sleepRemaining_; }
    QAbstractItemModel *chapters() const;
    QString error() const { return error_; }
    QString notice() const { return notice_; }
    // Another device moved the book that is parked here: jump there without syncing (the server already holds it). False when
    // nothing was moved: no book, playing, or already there.
    bool followRemotePosition(double sec);
    // Continue between listening and reading (docs/sync.md): park the paused book at a position derived from where the user
    // stopped READING, without telling the server. Until the user plays or seeks, every report to the server (pause, close,
    // the final sync) still carries the position the server holds, so an adoption nobody listens from changes nothing there.
    Q_INVOKABLE bool adoptPosition(double sec);
    // Undo of an adoption: back to the position before it, silently while it is still an adoption; if the user already played from
    // it, a normal seek to `prevSec`.
    Q_INVOKABLE void undoAdoption(double prevSec);
    bool positionAdopted() const { return adopted_; }
    double serverPositionSec() const { return serverShown_ ? serverRaw_ : -1.0; }
    QString serverDevice() const { return serverShown_ ? serverDevice_ : QString(); }
    // The core's input: what the server holds for `bookId` (sec < 0 clears). Only the loaded book is ever shown.
    void setServerPosition(const QString &bookId, double sec, const QString &device = {});
    void postNotice(const QString &text);   // shown for a few seconds, then cleared
    bool loading() const { return !pendingBookId_.isEmpty(); }

    QString bookId() const { return hasSession_ ? session_.bookId : QString(); }
    QAbstractItemModel *bookmarks() const { return bookmarks_; }
    int defaultSleepMinutes() const { return defaultSleepMinutes_; }
    void setDefaultSleepMinutes(int m);
    QString headsetMode() const { return headsetMode_; }
    void setHeadsetMode(const QString &mode);             // anything but "skip" / "chapter" is ignored
    int skipBackSec() const { return skipBackSec_; }
    int skipForwardSec() const { return skipForwardSec_; }
    void setSkipBackSec(int s);
    void setSkipForwardSec(int s);
    bool pauseOnUnplug() const { return pauseOnUnplug_; }
    void setPauseOnUnplug(bool on);
    double defaultRate() const { return defaultRate_; }
    void setDefaultRate(double r);                        // 0 = off, else 0.5..3
    // The next / previous media button (not the on-screen chapter buttons): follows headsetMode.
    void mediaNext();
    void mediaPrevious();
    // The audio route became noisy (the output reports it): pauses when pauseOnUnplug is on.
    void audioBecomingNoisy();

    // Casting (docs/cast-design.md 5.5). The output hands a remote device the token-free public URL of the file it was given:
    // this finds it by the track's path. False when the url is not one of this session's tracks or has no public form (offline).
    QString sessionIdForCast() const { return hasSession_ ? session_.sessionId : QString(); }   // the id AbsClient aliases on a reopen
    bool publicTrackFor(const QUrl &trackUrl, QUrl *publicUrl, QString *mime) const;
    // The server opened a new session for the book (the old one was forgotten): the public urls carry the session id, so they
    // change. `builder(index)` returns the public url of the track with that ABS index in the new session.
    void refreshPublicUrls(const std::function<QUrl(int)> &builder);
    // Hands the current file to whatever output is active now, at the current position, and resumes when playing. Used after the
    // route changes (this phone, a cast device) and after refreshPublicUrls().
    void rebindOutput();

    // Bookmarks are served by the ABS client (GET/POST/PATCH/DELETE /api/me/item/{id}/bookmark).
    void setBookmarkClient(AbsClient *client);
    // R3P-2: the stream urls carry the token of the time the book was loaded. `refresher` returns a url with the current one; it is
    // applied each time a file is handed to the output. `authRetry` refreshes the token (done(true) when it worked); the player
    // calls it once when the output reports a 401 and then reloads the file at the same position.
    void setUrlRefresher(std::function<QUrl(const QUrl &)> refresher) { urlRefresher_ = std::move(refresher); }
    void setAuthRetry(std::function<void(std::function<void(bool)>)> retry) { authRetry_ = std::move(retry); }
    // The token changed: hand the current file to the output again, at the same position, when nothing is playing (a playing
    // file keeps its connection; its next file, seek-reload or reconnect uses the new url).
    void reloadSourceIfIdle();
    // Remembers the playback rate, volume, mute flag and the sleep-timer default under "player/" (group of the given
    // QSettings, which must outlive the controller). Restores the saved rate right away.
    void setSettings(QSettings *settings);

    bool sleepActive() const { return sleepMode_ != SleepOff; }
    bool sleepEndOfChapter() const { return sleepMode_ == SleepChapter; }

public slots:
    Q_INVOKABLE void loadBook(const QString &bookId);
    Q_INVOKABLE void loadBookParked(const QString &bookId);   // like loadBook but never starts playing (not even with autoPlayOnLoad)
    Q_INVOKABLE void togglePlay();
    Q_INVOKABLE void play();
    // True when the book is at its very end. A media button or a resumption must not restart it (R3P-11); play() from the UI does.
    bool atEnd() const { return hasSession_ && positionSec_ >= session_.durationSec - 0.5; }
    Q_INVOKABLE void pause();
    Q_INVOKABLE void seek(double sec);
    Q_INVOKABLE void skip(double sec);
    Q_INVOKABLE void setRate(double r);
    // Clamped to 0..1. Raising the volume above 0 while muted unmutes.
    void setVolume(double v);
    void setMuted(bool m);
    Q_INVOKABLE void toggleMute();
    Q_INVOKABLE void nextChapter();
    Q_INVOKABLE void prevChapter();
    Q_INVOKABLE void seekToChapter(int i);
    Q_INVOKABLE void startSleep(int minutes);
    Q_INVOKABLE void startSleepEndOfChapter();
    Q_INVOKABLE void cancelSleep();
    Q_INVOKABLE void addBookmark();                       // "<chapter>, m:ss" at the current position
    Q_INVOKABLE void addBookmarkAt(double sec, const QString &title);   // Undo of a delete: the same time and title
    Q_INVOKABLE void removeBookmark(int row);
    Q_INVOKABLE void renameBookmark(int row, const QString &title);
    Q_INVOKABLE void stop();       // pause, final sync, close the session, unload
    void shutdown();               // same as stop(); call before the backend dies
    void tick();                   // advance timers; public for tests

signals:
    void hasBookChanged();
    void metadataChanged();
    void chapterChanged();
    void chaptersChanged();
    void positionChanged();
    void durationChanged();
    void rateChanged();
    void volumeChanged();
    void eqPresetChanged();
    void mutedChanged();
    void playingChanged();
    void bufferingChanged();
    void sleepChanged();
    void errorChanged();
    void noticeChanged();
    void loadingChanged();
    void bookIdChanged();
    void defaultSleepMinutesChanged();
    void headsetModeChanged();
    void skipSecondsChanged();
    void pauseOnUnplugChanged();
    void defaultRateChanged();
    void serverPositionChanged();
    void seeked(double sec);       // explicit jumps only, for MPRIS Seeked
    void bookFinished();           // played to the very end
    void finishedChanged();

private:
    enum SleepMode { SleepOff, SleepMinutes, SleepChapter };

    void onSessionStarted(const PlaybackSession &s);
    void onSessionFailed(const QString &bookId, const QString &err);
    void onOutputPosition(qint64 ms);
    void onOutputFinished();
    void onOutputError(const QString &msg);
    void onOutputBuffering(bool b);
    void onExternalPlayState(bool playing);
    void onRouteChanged(qint64 positionMs, bool keepPlaying);
    void clampRateToOutput();

    void accrue();                          // fold elapsed wall time into listened_
    void sync(bool close);
    void setPlaying(bool on);
    void setError(const QString &e);
    void setFinished(bool f);
    void jumpTo(double sec, bool emitSeeked);
    void startLoading(const QString &bookId, bool parked);
    int trackIndexFor(double sec) const;
    int chapterIndexFor(double sec) const;
    void updateChapter();
    void loadTrack(int idx, double offsetInTrackSec);
    void setFade(double f);
    void applyOutputGain();                 // fade * curve(volume) and the mute flag, to the output
    void sleepTick();
    void finishSleep();
    void setSleepRemaining(int v);
    void resetState();
    static QString sanitize(const QString &msg);

    QPointer<IPlaybackBackend> backend_;
    QPointer<IAudioOutput> out_;
    Options opts_;
    ChapterModel *chapterModel_;
    BookmarkModel *bookmarks_ = nullptr;
    QSettings *settings_ = nullptr;
    int defaultSleepMinutes_ = 30;
    QString headsetMode_;
    int skipBackSec_ = 15, skipForwardSec_ = 30;
    bool pauseOnUnplug_ = true;
    double defaultRate_ = 0;
    QTimer *timer_ = nullptr;

    PlaybackSession session_;
    bool hasSession_ = false;
    QString pendingBookId_;
    QVector<Chapter> chapters_;
    int trackIdx_ = 0;
    int preloadedTrack_ = -1;
    int chapterIdx_ = 0;
    double positionSec_ = 0;
    double rate_ = 1.0;
    double volume_ = 1.0;
    QString eqPreset_ = QStringLiteral("off");
    bool muted_ = false;
    bool wantPlay_ = false;
    bool parkOnLoad_ = false;       // the session being started is a parked load: do not play when it arrives
    QString serverBook_;            // the book serverRaw_ belongs to
    double serverRaw_ = -1;         // what the server holds for it (-1: unknown)
    QString serverDevice_;
    bool serverShown_ = false;      // with hysteresis, see updateServerMark()
    double serverEmitted_ = -1;
    QString serverEmittedDevice_;
    void updateServerMark();
    bool adopted_ = false;          // positionSec_ came from adoptPosition(): not yet listened from, not yet known to the server
    double adoptRestore_ = 0;       // the position the server holds, reported while adopted_
    bool buffering_ = false;
    QString error_;
    QString notice_;
    QTimer *noticeTimer_ = nullptr;

    qint64 lastTickMs_ = 0;
    qint64 lastSyncMs_ = 0;
    double listenedSec_ = 0;

    SleepMode sleepMode_ = SleepOff;
    qint64 sleepDeadlineMs_ = 0;    // opts_.clock() value at which the minutes timer ends
    double accruePos_ = 0;          // book position at the last accrue(): tells playing from suspended on a long gap
    bool finished_ = false;
    int sleepChapter_ = 0;
    int sleepRemaining_ = 0;
    double fade_ = 1.0;
    double lastEmitPos_ = -1;
    std::function<QUrl(const QUrl &)> urlRefresher_;
    std::function<void(std::function<void(bool)>)> authRetry_;
    bool authRetried_ = false;       // one refresh-and-reload per file
    QUrl trackUrl(int idx);
    void reloadCurrentFile();
    void onOutputErrorFinal(const QString &msg);
    bool ignoreOutputPos_ = false;   // true while we ourselves stop or replace the source
};

} // namespace abp
