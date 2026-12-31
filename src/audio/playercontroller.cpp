// SPDX-License-Identifier: MIT
#include "playercontroller.h"
#include "api/abs_client.h"
#include <QRegularExpression>
#include <QScopedValueRollback>
#include <QTimer>
#include <algorithm>
#include <chrono>
#include <cmath>
#ifndef ABP_NO_QT_MULTIMEDIA
#include <QAudio>
#endif

namespace abp {

static qint64 steadyMs()
{
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

PlayerController::PlayerController(IPlaybackBackend *backend, IAudioOutput *output,
                                   QObject *parent)
    : PlayerController(backend, output, Options{}, parent)
{
}

PlayerController::PlayerController(IPlaybackBackend *backend, IAudioOutput *output,
                                   const Options &opts, QObject *parent)
    : QObject(parent), backend_(backend), out_(output), opts_(opts),
      chapterModel_(new ChapterModel(this))
{
    if (!opts_.clock) opts_.clock = steadyMs;
    headsetMode_ = opts_.headsetMode;
    lastTickMs_ = lastSyncMs_ = opts_.clock();

    connect(backend_, &IPlaybackBackend::sessionStarted, this, &PlayerController::onSessionStarted);
    connect(backend_, &IPlaybackBackend::sessionFailed, this, &PlayerController::onSessionFailed);
    connect(out_, &IAudioOutput::positionChanged, this, &PlayerController::onOutputPosition);
    connect(out_, &IAudioOutput::finished, this, &PlayerController::onOutputFinished);
    connect(out_, &IAudioOutput::errorOccurred, this, &PlayerController::onOutputError);
    connect(out_, &IAudioOutput::bufferingChanged, this, &PlayerController::onOutputBuffering);
    connect(out_, &IAudioOutput::playStateChangedExternally, this, &PlayerController::onExternalPlayState);
    connect(out_, &IAudioOutput::routeChanged, this, &PlayerController::onRouteChanged);
    connect(out_, &IAudioOutput::notice, this, &PlayerController::postNotice);
    connect(out_, &IAudioOutput::capabilitiesChanged, this, &PlayerController::clampRateToOutput);

    if (opts_.tickIntervalMs > 0) {
        timer_ = new QTimer(this);
        timer_->setInterval(opts_.tickIntervalMs);
        connect(timer_, &QTimer::timeout, this, &PlayerController::tick);
        timer_->start();
    }
}

PlayerController::~PlayerController() { shutdown(); }

QAbstractItemModel *PlayerController::chapters() const { return chapterModel_; }

void PlayerController::setBookmarkClient(AbsClient *client)
{
    if (bookmarks_) return;
    bookmarks_ = new BookmarkModel(client, this);
    if (hasSession_) bookmarks_->setBookId(session_.bookId);
}

void PlayerController::setSettings(QSettings *settings)
{
    settings_ = settings;
    if (!settings_) return;
    defaultSleepMinutes_ = std::clamp(settings_->value(QStringLiteral("player/sleepMinutes"), defaultSleepMinutes_).toInt(), 1, 600);
    const QString hm = settings_->value(QStringLiteral("player/headsetMode"), headsetMode_).toString();
    if (hm == QLatin1String("skip") || hm == QLatin1String("chapter")) headsetMode_ = hm;
    skipBackSec_ = std::clamp(settings_->value(QStringLiteral("player/skipBackSec"), skipBackSec_).toInt(), 1, 600);
    skipForwardSec_ = std::clamp(settings_->value(QStringLiteral("player/skipForwardSec"), skipForwardSec_).toInt(), 1, 600);
    pauseOnUnplug_ = settings_->value(QStringLiteral("player/pauseOnUnplug"), pauseOnUnplug_).toBool();
    const double dr = settings_->value(QStringLiteral("player/defaultRate"), defaultRate_).toDouble();
    defaultRate_ = dr > 0 ? std::clamp(dr, 0.5, 3.0) : 0;
    const double r = std::clamp(settings_->value(QStringLiteral("player/rate"), rate_).toDouble(), 0.5, 3.0);
    if (!qFuzzyCompare(r, rate_)) {
        rate_ = r;
        out_->setRate(r);
        emit rateChanged();
    }
    eqPreset_ = eq::presetById(settings_->value(QStringLiteral("player/eqPreset"), eqPreset_).toString()).id;
    out_->setEqProfile(eq::presetById(eqPreset_));
    emit eqPresetChanged();
    const double v = std::clamp(settings_->value(QStringLiteral("player/volume"), volume_).toDouble(), 0.0, 1.0);
    const bool m = settings_->value(QStringLiteral("player/muted"), muted_).toBool();
    const bool vc = !qFuzzyCompare(v + 1.0, volume_ + 1.0), mc = m != muted_;
    volume_ = v;
    muted_ = m;
    applyOutputGain();
    if (vc) emit volumeChanged();
    if (mc) emit mutedChanged();
}

void PlayerController::setEqPreset(const QString &id)
{
    const eq::EqProfile p = eq::presetById(id);   // unknown ids fall back to Off
    if (p.id == eqPreset_) return;
    eqPreset_ = p.id;
    if (settings_) settings_->setValue(QStringLiteral("player/eqPreset"), eqPreset_);
    out_->setEqProfile(p);
    emit eqPresetChanged();
}

QVariantList PlayerController::eqPresets() const { return eq::presetsForUi(); }

void PlayerController::setDefaultSleepMinutes(int m)
{
    m = std::clamp(m, 1, 600);
    if (m == defaultSleepMinutes_) return;
    defaultSleepMinutes_ = m;
    if (settings_) settings_->setValue(QStringLiteral("player/sleepMinutes"), m);
    emit defaultSleepMinutesChanged();
}

void PlayerController::setHeadsetMode(const QString &mode)
{
    if ((mode != QLatin1String("skip") && mode != QLatin1String("chapter")) || mode == headsetMode_) return;
    headsetMode_ = mode;
    if (settings_) settings_->setValue(QStringLiteral("player/headsetMode"), mode);
    emit headsetModeChanged();
}

void PlayerController::setSkipBackSec(int s)
{
    s = std::clamp(s, 1, 600);
    if (s == skipBackSec_) return;
    skipBackSec_ = s;
    if (settings_) settings_->setValue(QStringLiteral("player/skipBackSec"), s);
    emit skipSecondsChanged();
}

void PlayerController::setSkipForwardSec(int s)
{
    s = std::clamp(s, 1, 600);
    if (s == skipForwardSec_) return;
    skipForwardSec_ = s;
    if (settings_) settings_->setValue(QStringLiteral("player/skipForwardSec"), s);
    emit skipSecondsChanged();
}

void PlayerController::setPauseOnUnplug(bool on)
{
    if (on == pauseOnUnplug_) return;
    pauseOnUnplug_ = on;
    if (settings_) settings_->setValue(QStringLiteral("player/pauseOnUnplug"), on);
    emit pauseOnUnplugChanged();
}

void PlayerController::setDefaultRate(double r)
{
    if (std::isnan(r)) return;
    r = r > 0 ? std::clamp(r, 0.5, 3.0) : 0.0;
    if (qFuzzyCompare(r + 1.0, defaultRate_ + 1.0)) return;
    defaultRate_ = r;
    if (settings_) settings_->setValue(QStringLiteral("player/defaultRate"), r);
    emit defaultRateChanged();
}

void PlayerController::mediaNext()
{
    if (headsetMode_ == QLatin1String("skip")) skip(skipForwardSec_);
    else nextChapter();
}

void PlayerController::mediaPrevious()
{
    if (headsetMode_ == QLatin1String("skip")) skip(-skipBackSec_);
    else prevChapter();
}

void PlayerController::audioBecomingNoisy()
{
    if (pauseOnUnplug_ && wantPlay_) pause();
}

void PlayerController::addBookmark()
{
    if (!hasSession_ || !bookmarks_) return;
    const qint64 s = qint64(positionSec_);
    const QString t = QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'));
    const QString ch = chapterTitle();
    bookmarks_->add(ch.isEmpty() ? QString() : QStringLiteral("%1, %2").arg(ch, t), positionSec_);
}

void PlayerController::addBookmarkAt(double sec, const QString &title) { if (hasSession_ && bookmarks_) bookmarks_->add(title, sec); }
void PlayerController::removeBookmark(int row) { if (bookmarks_) bookmarks_->remove(row); }
void PlayerController::renameBookmark(int row, const QString &title) { if (bookmarks_) bookmarks_->rename(row, title); }

QString PlayerController::chapterTitle() const
{
    return hasSession_ && chapterIdx_ < chapters_.size() ? chapters_[chapterIdx_].title : QString();
}
double PlayerController::chapterStartSec() const
{
    return hasSession_ && chapterIdx_ < chapters_.size() ? chapters_[chapterIdx_].startSec : 0;
}
double PlayerController::chapterEndSec() const
{
    return hasSession_ && chapterIdx_ < chapters_.size() ? chapters_[chapterIdx_].endSec : 0;
}

// ---- loading -------------------------------------------------------------

void PlayerController::loadBookParked(const QString &bookId) { startLoading(bookId, true); }
void PlayerController::loadBook(const QString &bookId) { startLoading(bookId, false); }

void PlayerController::startLoading(const QString &bookId, bool parked)
{
    if (!backend_) return;
    if (hasSession_) shutdown();   // closes the previous session with its final position
    setError({});
    pendingBookId_ = bookId;
    parkOnLoad_ = parked;
    emit loadingChanged();
    backend_->startSession(bookId);
}

void PlayerController::onSessionStarted(const PlaybackSession &s)
{
    if (pendingBookId_.isEmpty() || s.bookId != pendingBookId_) {
        // Superseded or cancelled request: do not leave a dangling server session.
        if (backend_ && !s.sessionId.isEmpty()) backend_->closeSession(s.sessionId, s.startSec, 0);
        return;
    }
    pendingBookId_.clear();
    emit loadingChanged();

    PlaybackSession ns = s;
    std::sort(ns.tracks.begin(), ns.tracks.end(),
              [](const AudioTrack &a, const AudioTrack &b) { return a.startOffsetSec < b.startOffsetSec; });
    if (ns.tracks.isEmpty()) {
        setError(tr("This book has no audio files."));
        if (backend_) backend_->closeSession(ns.sessionId, 0, 0);
        return;
    }
    if (ns.durationSec <= 0)
        ns.durationSec = ns.tracks.last().startOffsetSec + ns.tracks.last().durationSec;

    QVector<Chapter> ch = ns.chapters;
    std::sort(ch.begin(), ch.end(), [](const Chapter &a, const Chapter &b) { return a.startSec < b.startSec; });
    if (ch.isEmpty()) ch.append(Chapter{0, ns.title, 0, ns.durationSec});
    for (int i = 0; i < ch.size(); ++i) {
        ch[i].index = i;
        const double next = i + 1 < ch.size() ? ch[i + 1].startSec : ns.durationSec;
        if (ch[i].endSec <= ch[i].startSec || ch[i].endSec > next) ch[i].endSec = next;
    }

    session_ = ns;
    chapters_ = ch;
    chapterModel_->setChapters(chapters_);
    hasSession_ = true;
    if (timer_ && !timer_->isActive()) timer_->start();
    listenedSec_ = 0;
    lastTickMs_ = lastSyncMs_ = opts_.clock();
    positionSec_ = std::clamp(ns.startSec, 0.0, std::max(0.0, ns.durationSec));
    accruePos_ = positionSec_;
    setFinished(false);
    lastEmitPos_ = -1;
    preloadedTrack_ = -1;
    trackIdx_ = trackIndexFor(positionSec_);
    chapterIdx_ = chapterIndexFor(positionSec_);
    wantPlay_ = opts_.autoPlayOnLoad && !parkOnLoad_;
    parkOnLoad_ = false;
    buffering_ = false;
    setFade(1.0);
    applyOutputGain();
    const bool newRate = defaultRate_ > 0 && !qFuzzyCompare(rate_, defaultRate_);
    if (newRate) rate_ = defaultRate_;       // a book starts at the default speed (not remembered as the last used one)
    out_->setRate(rate_);
    out_->setEqProfile(eq::presetById(eqPreset_));   // the output may have been recreated since (Android: service restart)
    if (newRate) emit rateChanged();

    if (bookmarks_) bookmarks_->setBookId(session_.bookId);
    serverBook_.clear(); serverRaw_ = -1; serverDevice_.clear();   // the core seeds it again from bookIdChanged
    updateServerMark();
    emit bookIdChanged();
    emit hasBookChanged();
    emit metadataChanged();
    emit durationChanged();
    emit chaptersChanged();
    emit chapterChanged();
    emit positionChanged();
    emit playingChanged();

    loadTrack(trackIdx_, positionSec_ - session_.tracks[trackIdx_].startOffsetSec);
    if (wantPlay_) out_->play();
}

void PlayerController::onSessionFailed(const QString &bookId, const QString &err)
{
    if (bookId != pendingBookId_) return;
    pendingBookId_.clear();
    emit loadingChanged();
    setError(sanitize(err));
}

QUrl PlayerController::trackUrl(int idx)
{
    QUrl &u = session_.tracks[idx].url;
    if (urlRefresher_) u = urlRefresher_(u);
    return u;
}

void PlayerController::reloadCurrentFile()
{
    if (!hasSession_ || trackIdx_ < 0 || trackIdx_ >= session_.tracks.size()) return;
    const bool resume = wantPlay_;
    const bool retried = authRetried_;
    struct Restore { bool &r; bool v; ~Restore() { r = v; } } keep{authRetried_, retried};   // loadTrack resets it
    loadTrack(trackIdx_, positionSec_ - session_.tracks[trackIdx_].startOffsetSec);
    if (resume) out_->play();
}

void PlayerController::reloadSourceIfIdle()
{
    if (!hasSession_ || wantPlay_) return;
    reloadCurrentFile();
}

void PlayerController::loadTrack(int idx, double offsetInTrackSec)
{
    trackIdx_ = idx;
    preloadedTrack_ = -1;
    // Replacing the source makes a real output report "position 0" on the spot; that is not the book position.
    QScopedValueRollback<bool> quiet(ignoreOutputPos_, true);
    authRetried_ = false;
    out_->setSource(trackUrl(idx), qint64(std::llround(offsetInTrackSec * 1000.0)));
}

// ---- transport -----------------------------------------------------------

void PlayerController::play()
{
    if (!hasSession_ || wantPlay_) return;
    accrue();
    adopted_ = false;   // listening from here makes it the real position
    setError({});
    lastSyncMs_ = opts_.clock();
    // Restarting a finished book starts from the top.
    if (positionSec_ >= session_.durationSec - 0.5) jumpTo(0, true);
    setPlaying(true);
    out_->play();
}

void PlayerController::pause()
{
    if (!hasSession_ || !wantPlay_) return;
    accrue();
    setPlaying(false);
    out_->pause();
    sync(false);
}

void PlayerController::togglePlay() { wantPlay_ ? pause() : play(); }

void PlayerController::seek(double sec)
{
    if (!hasSession_) return;
    adopted_ = false;
    jumpTo(sec, true);
    sync(false);
}

void PlayerController::skip(double sec)
{
    if (hasSession_) seek(positionSec_ + sec);
}

void PlayerController::setRate(double r)
{
    if (std::isnan(r)) return;
    r = std::clamp(r, 0.5, std::min(3.0, out_->maxRate()));   // a cast device may be slower than the 3.0 the phone does
    if (qFuzzyCompare(r, rate_)) return;
    accrue();
    rate_ = r;
    out_->setRate(r);
    if (settings_) settings_->setValue(QStringLiteral("player/rate"), r);
    emit rateChanged();
}

void PlayerController::setVolume(double v)
{
    if (std::isnan(v)) return;
    v = std::clamp(v, 0.0, 1.0);
    const bool unmute = muted_ && v > 0.0;
    if (!qFuzzyCompare(v + 1.0, volume_ + 1.0)) {
        volume_ = v;
        if (settings_) settings_->setValue(QStringLiteral("player/volume"), v);
        if (unmute) {
            muted_ = false;
            if (settings_) settings_->setValue(QStringLiteral("player/muted"), false);
        }
        applyOutputGain();
        out_->userVolumeChanged(v);
        emit volumeChanged();
        if (unmute) emit mutedChanged();
    } else if (unmute) {
        setMuted(false);
    }
}

void PlayerController::setMuted(bool m)
{
    if (m == muted_) return;
    muted_ = m;
    if (settings_) settings_->setValue(QStringLiteral("player/muted"), m);
    applyOutputGain();
    emit mutedChanged();
}

void PlayerController::toggleMute() { setMuted(!muted_); }

void PlayerController::nextChapter()
{
    if (hasSession_ && chapterIdx_ + 1 < chapters_.size()) seekToChapter(chapterIdx_ + 1);
}

void PlayerController::prevChapter()
{
    if (!hasSession_) return;
    if (positionSec_ - chapters_[chapterIdx_].startSec > opts_.prevChapterRestartSec || chapterIdx_ == 0)
        seekToChapter(chapterIdx_);
    else
        seekToChapter(chapterIdx_ - 1);
}

void PlayerController::seekToChapter(int i)
{
    if (hasSession_ && i >= 0 && i < chapters_.size()) seek(chapters_[i].startSec);
}

void PlayerController::stop() { shutdown(); }

void PlayerController::shutdown()
{
    pendingBookId_.clear();
    if (!hasSession_) return;
    accrue();
    wantPlay_ = false;
    if (out_) out_->pause();
    sync(true);   // before the output is torn down: stopping it reports position 0
    if (out_) {
        QScopedValueRollback<bool> quiet(ignoreOutputPos_, true);
        out_->stop();
    }
    resetState();
}

void PlayerController::resetState()
{
    hasSession_ = false;
    adopted_ = false;
    serverBook_.clear(); serverRaw_ = -1; serverDevice_.clear();
    updateServerMark();
    session_ = {};
    chapters_.clear();
    chapterModel_->setChapters({});
    positionSec_ = 0;
    chapterIdx_ = 0;
    trackIdx_ = 0;
    buffering_ = false;
    sleepMode_ = SleepOff;
    sleepDeadlineMs_ = 0;
    sleepRemaining_ = 0;
    setFinished(false);
    fade_ = 1.0;
    if (bookmarks_) bookmarks_->setBookId({});
    emit bookIdChanged();
    emit hasBookChanged();
    emit metadataChanged();
    emit durationChanged();
    emit chaptersChanged();
    emit chapterChanged();
    emit positionChanged();
    emit playingChanged();
    emit bufferingChanged();
    emit sleepChanged();
}

void PlayerController::setPlaying(bool on)
{
    if (wantPlay_ == on) return;
    wantPlay_ = on;
    emit playingChanged();
}

void PlayerController::setFinished(bool f)
{
    if (finished_ == f) return;
    finished_ = f;
    emit finishedChanged();
}

void PlayerController::setError(const QString &e)
{
    if (error_ == e) return;
    error_ = e;
    emit errorChanged();
}

bool PlayerController::followRemotePosition(double sec)
{
    if (!hasSession_ || wantPlay_ || std::isnan(sec) || std::fabs(positionSec_ - sec) < 1.0) return false;
    adopted_ = false;    // the server's position is the truth again
    jumpTo(sec, true);   // no sync(): the server holds this position already
    return true;
}

bool PlayerController::adoptPosition(double sec)
{
    if (!hasSession_ || wantPlay_ || std::isnan(sec) || std::fabs(positionSec_ - sec) < 1.0) return false;
    if (!adopted_) { adopted_ = true; adoptRestore_ = positionSec_; }
    jumpTo(sec, true);   // no sync(): the server must not learn a position nobody has listened from
    return true;
}

void PlayerController::undoAdoption(double prevSec)
{
    if (!hasSession_ || std::isnan(prevSec)) return;
    if (adopted_ && !wantPlay_) {
        adopted_ = false;
        if (std::fabs(positionSec_ - adoptRestore_) >= 0.5) jumpTo(adoptRestore_, true);   // the server holds it: no sync
        return;
    }
    seek(prevSec);       // already listened from: a real move, uploaded like any seek
}

void PlayerController::postNotice(const QString &text)
{
    if (!noticeTimer_) {
        noticeTimer_ = new QTimer(this);
        noticeTimer_->setSingleShot(true);
        noticeTimer_->setInterval(6000);
        connect(noticeTimer_, &QTimer::timeout, this, [this] { notice_.clear(); emit noticeChanged(); });
    }
    notice_ = text;
    emit noticeChanged();
    noticeTimer_->start();
}

int PlayerController::trackIndexFor(double sec) const
{
    int idx = 0;
    for (int i = 0; i < session_.tracks.size(); ++i)
        if (session_.tracks[i].startOffsetSec <= sec + 1e-6) idx = i;
    return idx;
}

int PlayerController::chapterIndexFor(double sec) const
{
    int idx = 0;
    for (int i = 0; i < chapters_.size(); ++i)
        if (chapters_[i].startSec <= sec + 1e-6) idx = i;
    return idx;
}

void PlayerController::updateChapter()
{
    const int ci = chapterIndexFor(positionSec_);
    if (ci != chapterIdx_) {
        chapterIdx_ = ci;
        emit chapterChanged();
    }
}

void PlayerController::setServerPosition(const QString &bookId, double sec, const QString &device)
{
    if (!hasSession_ || bookId != session_.bookId) return;   // only the loaded book has a marker
    if (sec < 0 || std::isnan(sec)) {
        if (serverBook_ == bookId) { serverBook_.clear(); serverRaw_ = -1; serverDevice_.clear(); }
    } else {
        serverBook_ = bookId;
        serverRaw_ = sec;
        serverDevice_ = device;
    }
    updateServerMark();
}

// Drawn when the server's position is 30 s or more from this device's, hidden again once it is within 15 s (so the marker does
// not blink at the edge while the position creeps). Never for a book that is not the loaded one.
void PlayerController::updateServerMark()
{
    bool show = false;
    if (hasSession_ && !serverBook_.isEmpty() && serverBook_ == session_.bookId && serverRaw_ >= 0) {
        const double d = std::fabs(serverRaw_ - positionSec_);
        show = serverShown_ ? d >= 15.0 : d >= 30.0;
    }
    const double value = show ? serverRaw_ : -1.0;
    const QString dev = show ? serverDevice_ : QString();
    if (show == serverShown_ && value == serverEmitted_ && dev == serverEmittedDevice_) return;
    serverShown_ = show;
    serverEmitted_ = value;
    serverEmittedDevice_ = dev;
    emit serverPositionChanged();
}

void PlayerController::jumpTo(double sec, bool emitSeeked)
{
    if (std::isnan(sec)) return;   // a NaN from QML would poison the position and llround() it
    accrue();
    sec = std::clamp(sec, 0.0, std::max(0.0, session_.durationSec));
    positionSec_ = sec;
    accruePos_ = sec;   // a jump is not listening
    updateServerMark();
    setFinished(false);
    const int ti = trackIndexFor(sec);
    const double off = sec - session_.tracks[ti].startOffsetSec;
    if (ti != trackIdx_) {
        loadTrack(ti, off);
        if (wantPlay_) out_->play();
    } else {
        out_->seek(qint64(std::llround(off * 1000.0)));
    }
    updateChapter();
    // An explicit move re-anchors "end of chapter" to the chapter the user landed in: seeking past the boundary must not
    // fire at once, and seeking back must not keep the old chapter.
    if (sleepMode_ == SleepChapter) sleepChapter_ = chapterIdx_;
    lastEmitPos_ = sec;
    emit positionChanged();
    if (emitSeeked) emit seeked(sec);
    sleepTick();
}

// ---- output events -------------------------------------------------------

void PlayerController::onOutputPosition(qint64 ms)
{
    if (!hasSession_ || ignoreOutputPos_) return;
    positionSec_ = session_.tracks[trackIdx_].startOffsetSec + ms / 1000.0;
    updateChapter();
    if (lastEmitPos_ < 0 || std::abs(positionSec_ - lastEmitPos_) >= 0.2) {
        lastEmitPos_ = positionSec_;
        emit positionChanged();
        updateServerMark();
    }
    const int next = trackIdx_ + 1;
    if (next < session_.tracks.size() && preloadedTrack_ != next) {
        const double trackEnd = session_.tracks[trackIdx_].startOffsetSec + session_.tracks[trackIdx_].durationSec;
        if (trackEnd - positionSec_ <= opts_.preloadLeadSec) {
            preloadedTrack_ = next;
            out_->preload(trackUrl(next));
        }
    }
    sleepTick();
}

void PlayerController::onOutputFinished()
{
    if (!hasSession_) return;
    if (trackIdx_ + 1 < session_.tracks.size()) {
        const int next = trackIdx_ + 1;
        positionSec_ = session_.tracks[next].startOffsetSec;
        loadTrack(next, 0);
        if (wantPlay_) out_->play();
        updateChapter();
        emit positionChanged();
        return;
    }
    accrue();
    positionSec_ = session_.durationSec;
    updateChapter();
    emit positionChanged();
    setPlaying(false);
    sync(false);
    setFinished(true);
    emit bookFinished();
}

void PlayerController::onOutputError(const QString &msg)
{
    if (!hasSession_) return;
    // R3P-2: a 401 on a file means the token in its url (or the player's header) has expired. Refresh once, reload the file at
    // the same position and go on, instead of showing "sign in" for a session that is fine.
    if (authRetry_ && !authRetried_ && (msg.contains(QLatin1String("401")) || msg.contains(QLatin1String("nauthori")))) {
        authRetried_ = true;
        const QString id = session_.bookId;
        QPointer<PlayerController> self(this);
        authRetry_([self, id](bool ok) {
            if (!self || !self->hasSession_ || self->session_.bookId != id) return;
            if (ok) { self->reloadCurrentFile(); return; }
            self->onOutputErrorFinal(QStringLiteral("401: not authorised"));
        });
        return;
    }
    onOutputErrorFinal(msg);
}

void PlayerController::onOutputErrorFinal(const QString &msg)
{
    accrue();
    setError(sanitize(msg));
    wantPlay_ = false;
    if (out_) out_->pause();   // the output's slot keeps its own want-to-play: a later reload or rebuild would resume audio by itself
    setPlaying(false);
    sync(false);
}

void PlayerController::onOutputBuffering(bool b)
{
    if (buffering_ == b) return;
    accrue();
    buffering_ = b;
    emit bufferingChanged();
}

// ---- accounting and sync -------------------------------------------------

// Fold the wall time since the last call into listened_ (only while really
// playing) and the minutes sleep countdown (always, like a kitchen timer).
void PlayerController::accrue()
{
    const qint64 now = opts_.clock();
    // A suspend/resume or stalled loop must not credit hours of listening.
    const qint64 raw = std::max<qint64>(now - lastTickMs_, 0);
    double dt = std::min<qint64>(raw, 5000) / 1000.0;
    const bool listening = hasSession_ && wantPlay_ && !buffering_;
    if (listening && raw > 5000) {
        // A long gap is either a stalled loop (audio kept playing) or a suspend (it did not). The book position tells
        // which: credit what the audio provably advanced (in wall seconds at the current rate), never more than elapsed.
        const double played = (positionSec_ - accruePos_) / std::max(rate_, 0.1);
        if (played > dt) dt = std::min(double(raw) / 1000.0, played);
    }
    lastTickMs_ = now;
    accruePos_ = positionSec_;
    if (listening) listenedSec_ += dt;
}

void PlayerController::sync(bool close)
{
    if (!hasSession_ || !backend_) return;
    accrue();
    const double listened = listenedSec_;
    listenedSec_ = 0;
    lastSyncMs_ = opts_.clock();
    const double reported = adopted_ ? adoptRestore_ : positionSec_;   // an adoption nobody listened from is not reported
    if (close) backend_->closeSession(session_.sessionId, reported, listened);
    else backend_->syncSession(session_.sessionId, reported, listened);
}

void PlayerController::tick()
{
    if (!hasSession_) { if (timer_) timer_->stop(); return; }   // nothing loaded: nothing to count; the next session restarts it
    accrue();
    sleepTick();
    if (hasSession_ && wantPlay_ && opts_.clock() - lastSyncMs_ >= opts_.syncIntervalMs) sync(false);
}

// ---- sleep timer ---------------------------------------------------------

void PlayerController::startSleep(int minutes)
{
    if (!hasSession_ || minutes <= 0) return;
    setDefaultSleepMinutes(minutes);
    accrue();
    sleepMode_ = SleepMinutes;
    // A monotonic deadline, not a countdown fed by ticks: a stalled or slow tick loop cannot stretch it.
    sleepDeadlineMs_ = opts_.clock() + qint64(minutes) * 60000;
    sleepTick();
}

void PlayerController::startSleepEndOfChapter()
{
    if (!hasSession_) return;
    accrue();
    sleepMode_ = SleepChapter;
    sleepChapter_ = chapterIdx_;
    sleepTick();
}

void PlayerController::cancelSleep()
{
    if (sleepMode_ == SleepOff) return;
    sleepMode_ = SleepOff;
    setFade(1.0);
    setSleepRemaining(0);
}

void PlayerController::setFade(double f)
{
    if (qFuzzyCompare(f, fade_)) return;
    fade_ = f;
    applyOutputGain();
}

// QAudio::convertVolume(v, Logarithmic, Linear) without Qt Multimedia (the iOS app does not link it): -log10(1 - v) / 2, which is
// -40 dB at the bottom of the slider and unity from 0.99 up. Matches Qt's numbers (0.5 -> 0.1505, 0.9 -> 0.5).
static double logVolumeToLinear(double v)
{
#ifndef ABP_NO_QT_MULTIMEDIA
    return double(QAudio::convertVolume(float(v), QAudio::LogarithmicVolumeScale, QAudio::LinearVolumeScale));
#else
    const float f = float(v);   // single precision, like Qt (the tests compare against QAudio::convertVolume)
    if (f <= 0.0f) return 0.0;
    if (f >= 0.99f) return 1.0;
    return double(float(-std::log10(1.0 - double(f)) / 2.0));   // computed in double, rounded to float, as Qt returns it
#endif
}

// The slider is a linear UI position; the output gets a perceptual (logarithmic) gain, scaled by
// the sleep-timer fade so the fade is relative to the user's volume and ends exactly on it.
void PlayerController::applyOutputGain()
{
    if (!out_) return;
    const double curved = volume_ >= 1.0 ? 1.0
        : logVolumeToLinear(volume_);
    out_->setVolume(std::clamp(curved, 0.0, 1.0) * fade_);
    out_->setMuted(muted_);
}

void PlayerController::setSleepRemaining(int v)
{
    if (v == sleepRemaining_) return;
    sleepRemaining_ = v;
    emit sleepChanged();
}

// Recompute remaining time, apply the fade, and pause when it runs out.
void PlayerController::sleepTick()
{
    if (sleepMode_ == SleepOff || !hasSession_) return;
    double left;
    if (sleepMode_ == SleepMinutes) {
        left = double(sleepDeadlineMs_ - opts_.clock()) / 1000.0;
    } else if (chapterIdx_ > sleepChapter_) {
        left = 0;   // overshot the boundary between two position updates
    } else {
        left = (chapters_[sleepChapter_].endSec - positionSec_) / rate_;
    }
    if (left <= 0.0) {
        finishSleep();
        return;
    }
    setSleepRemaining(int(std::ceil(left)));
    setFade(opts_.fadeSec > 0 && left < opts_.fadeSec ? std::max(0.0, left / opts_.fadeSec) : 1.0);
}

void PlayerController::finishSleep()
{
    sleepMode_ = SleepOff;
    sleepDeadlineMs_ = 0;
    if (wantPlay_) {
        accrue();
        setPlaying(false);
        out_->pause();
        sync(false);
    }
    setFade(1.0);   // audible again when the user presses play
    setSleepRemaining(0);
}

QString PlayerController::sanitize(const QString &msg)
{
    // Stream urls carry the auth token in the query string: never surface it.
    QString m = msg;
    m.replace(QRegularExpression(QStringLiteral("(\\w+://[^\\s?\"')]*)\\?[^\\s\"')]*")), QStringLiteral("\\1"));
    m.replace(QRegularExpression(QStringLiteral("Bearer\\s+\\S+"), QRegularExpression::CaseInsensitiveOption),
              QStringLiteral("Bearer <redacted>"));
    return m;
}


// ---- casting ---------------------------------------------------------------

bool PlayerController::publicTrackFor(const QUrl &trackUrl, QUrl *publicUrl, QString *mime) const
{
    if (!hasSession_) return false;
    for (const AudioTrack &t : session_.tracks) {
        if (t.url.host() == trackUrl.host() && t.url.port(-1) == trackUrl.port(-1) && t.url.path() == trackUrl.path()) {
            if (t.publicUrl.isEmpty()) return false;
            if (publicUrl) *publicUrl = t.publicUrl;
            if (mime) *mime = t.mime;
            return true;
        }
    }
    return false;
}

void PlayerController::refreshPublicUrls(const std::function<QUrl(int)> &builder)
{
    if (!hasSession_) return;
    for (AudioTrack &t : session_.tracks) t.publicUrl = builder(t.index);
}

void PlayerController::rebindOutput()
{
    if (!hasSession_ || !out_ || trackIdx_ < 0 || trackIdx_ >= session_.tracks.size()) return;
    out_->setRate(rate_);
    applyOutputGain();
    out_->setEqProfile(eq::presetById(eqPreset_));
    reloadCurrentFile();
}

void PlayerController::clampRateToOutput()
{
    if (!out_) return;
    const double mx = std::min(3.0, out_->maxRate());
    if (rate_ > mx + 1e-9) {
        accrue();
        rate_ = mx;
        out_->setRate(rate_);
        emit rateChanged();
        postNotice(tr("Speed limited to %1x on this device.").arg(mx, 0, 'g', 3));
    }
}

// The device was paused or resumed by someone else (its remote, another app): follow it, and stop or start the listening clock.
void PlayerController::onExternalPlayState(bool playing)
{
    if (!hasSession_ || playing == wantPlay_) return;
    accrue();
    if (playing) adopted_ = false;
    setPlaying(playing);
    if (!playing) sync(false);
}

// The active output changed. positionMs is the old output's position in the current file; keepPlaying is false when the old one
// went away on its own (a lost device): never start sound on the phone by surprise.
void PlayerController::onRouteChanged(qint64 positionMs, bool keepPlaying)
{
    if (!hasSession_) return;
    accrue();
    if (positionMs >= 0 && trackIdx_ >= 0 && trackIdx_ < session_.tracks.size()) {
        positionSec_ = std::clamp(session_.tracks[trackIdx_].startOffsetSec + positionMs / 1000.0, 0.0, std::max(0.0, session_.durationSec));
        accruePos_ = positionSec_;
        lastEmitPos_ = positionSec_;
        updateChapter();
        emit positionChanged();
    }
    if (!keepPlaying && wantPlay_) {
        setPlaying(false);
        sync(false);
    }
    clampRateToOutput();
    rebindOutput();
}

} // namespace abp
