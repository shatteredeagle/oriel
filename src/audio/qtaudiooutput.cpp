// SPDX-License-Identifier: MIT
#include "qtaudiooutput.h"
#include <QAudioOutput>
#include <QMediaPlayer>
#ifdef Q_OS_UNIX
#include <dlfcn.h>
#endif

namespace abp {

struct QtAudioOutput::Slot {
    QMediaPlayer player;
    QAudioOutput sink;
    QUrl url;
    qint64 pendingStart = -1;  // applied once the media is loaded
    bool loaded = false;
    bool wantPlay = false;
    Slot() { player.setAudioOutput(&sink); }
};

// Qt's FFmpeg backend lets libav print "Input #0, ... from '<url>'" to stderr, and our stream urls carry
// the API token. Lower libav's log level to errors (set ABP_FFMPEG_LOG=1 to keep it). Unix only for now.
// libavutil is loaded lazily by the multimedia plugin, so this is retried until the library is found.
static void quietLibav()
{
#ifdef Q_OS_UNIX
    static bool done = false;
    if (done || qEnvironmentVariableIsSet("ABP_FFMPEG_LOG")) return;
    using SetLevel = void (*)(int);
    for (int v = 62; v >= 55 && !done; --v) {
        const QByteArray name = "libavutil.so." + QByteArray::number(v);
        if (void *h = dlopen(name.constData(), RTLD_LAZY | RTLD_NOLOAD)) {
            if (auto fn = reinterpret_cast<SetLevel>(dlsym(h, "av_log_set_level"))) { fn(16 /* AV_LOG_ERROR */); done = true; }
            dlclose(h);
        }
    }
#endif
}

QtAudioOutput::QtAudioOutput(QObject *parent) : IAudioOutput(parent)
{
    for (auto &s : slots_) {
        s = std::make_unique<Slot>();
        wire(*s);
    }
    quietLibav();
}

QtAudioOutput::~QtAudioOutput() = default;

void QtAudioOutput::wire(Slot &s)
{
    Slot *sp = &s;
    auto isActive = [this, sp] { return sp == slots_[active_].get(); };
    connect(&s.player, &QMediaPlayer::positionChanged, this, [this, sp, isActive](qint64 ms) {
        // Hold back the transient position of a seek that has not been applied yet.
        if (isActive() && sp->pendingStart < 0) emit positionChanged(ms);
    });
    connect(&s.player, &QMediaPlayer::mediaStatusChanged, this,
            [this, sp](QMediaPlayer::MediaStatus st) { onStatus(*sp, int(st)); });
    connect(&s.player, &QMediaPlayer::errorOccurred, this,
            [this, isActive](QMediaPlayer::Error, const QString &msg) {
                if (isActive()) emit errorOccurred(msg);
            });
}

void QtAudioOutput::onStatus(Slot &s, int status)
{
    const bool act = &s == slots_[active_].get();
    switch (QMediaPlayer::MediaStatus(status)) {
    case QMediaPlayer::LoadedMedia:
    case QMediaPlayer::BufferedMedia:
        s.loaded = true;
        if (act) emit bufferingChanged(false);
        apply(s);
        break;
    case QMediaPlayer::LoadingMedia:
    case QMediaPlayer::StalledMedia:
    case QMediaPlayer::BufferingMedia:
        if (act) emit bufferingChanged(true);
        break;
    case QMediaPlayer::EndOfMedia:
        if (act) emit finished();
        break;
    case QMediaPlayer::InvalidMedia:
        if (act) emit bufferingChanged(false);
        break;
    default:
        break;
    }
}

// Run once media is loaded: honour a queued start position, then play if asked.
void QtAudioOutput::apply(Slot &s)
{
    if (s.pendingStart >= 0) {
        s.player.setPosition(s.pendingStart);
        s.pendingStart = -1;
    }
    if (s.wantPlay) s.player.play();
}

void QtAudioOutput::setSource(const QUrl &url, qint64 startMs)
{
    quietLibav();
    if (standby().url == url && standby().loaded && !url.isEmpty()) {
        // Preloaded: swap, retire the old player.
        Slot &old = active();
        old.wantPlay = false;
        old.player.stop();
        old.url.clear();
        old.loaded = false;
        active_ = 1 - active_;
        Slot &s = active();
        s.pendingStart = startMs > 0 ? startMs : -1;
        s.player.setPlaybackRate(rate_);
        s.sink.setVolume(float(volume_));
        s.sink.setMuted(muted_);
        s.wantPlay = false;
        if (startMs > 0) s.player.setPosition(startMs);
        s.pendingStart = -1;
        emit bufferingChanged(false);
        return;
    }
    Slot &s = active();
    s.wantPlay = false;
    s.player.stop();
    s.loaded = false;
    s.url = url;
    s.pendingStart = startMs > 0 ? startMs : -1;
    s.player.setPlaybackRate(rate_);
    s.sink.setVolume(float(volume_));
    s.sink.setMuted(muted_);
    s.player.setSource(playable(url));
}

void QtAudioOutput::preload(const QUrl &url)
{
    Slot &s = standby();
    if (s.url == url) return;
    s.wantPlay = false;
    s.loaded = false;
    s.url = url;
    s.pendingStart = -1;
    s.player.setSource(playable(url));
}

void QtAudioOutput::play()
{
    Slot &s = active();
    s.wantPlay = true;
    // Before load completes the status handler starts playback after seeking.
    if (s.loaded || (s.pendingStart < 0 && !s.url.isEmpty())) s.player.play();
}

void QtAudioOutput::pause()
{
    Slot &s = active();
    s.wantPlay = false;
    s.player.pause();
}

void QtAudioOutput::seek(qint64 ms)
{
    Slot &s = active();
    if (s.loaded) s.player.setPosition(ms);
    else s.pendingStart = ms;
}

void QtAudioOutput::setRate(double rate)
{
    rate_ = rate;
    for (auto &s : slots_) s->player.setPlaybackRate(rate);
}

void QtAudioOutput::setVolume(double linear)
{
    volume_ = linear;
    for (auto &s : slots_) s->sink.setVolume(float(linear));
}

void QtAudioOutput::setMuted(bool muted)
{
    muted_ = muted;
    for (auto &s : slots_) s->sink.setMuted(muted);
}

void QtAudioOutput::stop()
{
    for (auto &s : slots_) {
        s->wantPlay = false;
        s->player.stop();
        s->player.setSource(QUrl());
        s->url.clear();
        s->loaded = false;
        s->pendingStart = -1;
    }
}

QList<QAudioOutput *> QtAudioOutput::sinks() const { return {&slots_[0]->sink, &slots_[1]->sink}; }

qint64 QtAudioOutput::positionMs() const { return active().player.position(); }

} // namespace abp
