// SPDX-License-Identifier: MIT
// AvPlayerAudioOutput: AVPlayer based IAudioOutput. Compiled with ARC (src/audio/CMakeLists.txt). See avplayeroutput.h.
#include "avplayeroutput.h"

#include <QPointer>
#include <cmath>
#include <memory>

#import <AVFoundation/AVFoundation.h>
#import <Foundation/Foundation.h>

#include "audiosession_ios.h"

// KVO target that forwards to a block. One per slot.
@interface OrielAvObserver : NSObject
@property(nonatomic, copy) void (^handler)(NSString *keyPath);
@end
@implementation OrielAvObserver
- (void)observeValueForKeyPath:(NSString *)keyPath ofObject:(id)object change:(NSDictionary *)change context:(void *)context
{
    if (self.handler) self.handler(keyPath);
}
@end

namespace abp {

namespace {
// The documented AVURLAsset option for request headers is not declared in the public headers but is honoured by
// AVFoundation (progressive and HLS) on every iOS release; used by most open source players.
NSString *const kHeadersKey = @"AVURLAssetHTTPHeaderFieldsKey";
}

struct AvPlayerAudioOutput::Impl {
    struct Slot {
        AVPlayer *player = nil;
        OrielAvObserver *obs = nil;
        AVPlayerItem *item = nil;
        id timeToken = nil;
        id endToken = nil;
        QUrl url;
        qint64 pendingStart = -1;   // applied once the item is ready
        bool loaded = false;
        bool wantPlay = false;
        bool pinned = false;        // local file, or read through the loopback relay (which adds the headers itself): a header refresh changes nothing
        int seeking = 0;            // seeks in flight: positions are held back until they finish
    };

    AvPlayerAudioOutput *q = nullptr;
    std::shared_ptr<bool> alive = std::make_shared<bool>(true);
    Slot slotArr[2];
    int active = 0;
    double rate = 1.0;
    double volume = 1.0;
    bool muted = false;
    HeaderProvider headers;
    std::function<QUrl(const QUrl &)> *rewrite = nullptr;   // points at the owner's member

    Slot &act() { return slotArr[active]; }
    Slot &standby() { return slotArr[1 - active]; }
    bool isActive(const Slot *s) const { return s == &slotArr[active]; }

    void init()
    {
        for (int i = 0; i < 2; ++i) {
            Slot &s = slotArr[i];
            s.player = [[AVPlayer alloc] init];
            s.player.automaticallyWaitsToMinimizeStalling = YES;
            s.player.actionAtItemEnd = AVPlayerActionAtItemEndPause;
            s.obs = [[OrielAvObserver alloc] init];
            Slot *sp = &s;
            auto alivePtr = alive;
            AvPlayerAudioOutput::Impl *self = this;
            s.obs.handler = ^(NSString *keyPath) {
                dispatch_async(dispatch_get_main_queue(), ^{
                    if (!*alivePtr) return;
                    if ([keyPath isEqualToString:@"status"]) self->onItemStatus(*sp);
                    else self->onTimeControl(*sp);
                });
            };
            [s.player addObserver:s.obs forKeyPath:@"timeControlStatus" options:NSKeyValueObservingOptionNew context:nil];
            s.timeToken = [s.player addPeriodicTimeObserverForInterval:CMTimeMake(1, 4)
                                                                 queue:dispatch_get_main_queue()
                                                            usingBlock:^(CMTime t) {
                if (!*alivePtr) return;
                if (self->isActive(sp) && sp->loaded && sp->pendingStart < 0 && sp->seeking == 0 && CMTIME_IS_NUMERIC(t))
                    emit self->q->positionChanged(qint64(std::llround(CMTimeGetSeconds(t) * 1000.0)));
            }];
        }
    }

    void shutdown()
    {
        *alive = false;
        for (Slot &s : slotArr) {
            clear(s);
            if (s.timeToken) [s.player removeTimeObserver:s.timeToken];
            s.timeToken = nil;
            @try { [s.player removeObserver:s.obs forKeyPath:@"timeControlStatus"]; } @catch (NSException *) {}
            s.obs.handler = nil;
        }
    }

    // Drops the item of a slot (observers, end notification) and silences the player.
    void clear(Slot &s)
    {
        s.wantPlay = false;
        s.loaded = false;
        s.pendingStart = -1;
        s.seeking = 0;
        s.url = QUrl();
        detachItem(s);
        [s.player pause];
        [s.player replaceCurrentItemWithPlayerItem:nil];
    }

    void detachItem(Slot &s)
    {
        if (s.item) {
            @try { [s.item removeObserver:s.obs forKeyPath:@"status"]; } @catch (NSException *) {}
            s.item = nil;
        }
        if (s.endToken) {
            [[NSNotificationCenter defaultCenter] removeObserver:s.endToken];
            s.endToken = nil;
        }
    }

    AVPlayerItem *makeItem(const QUrl &url, bool *pinned = nullptr)
    {
        NSMutableDictionary *opts = [NSMutableDictionary dictionary];
        const QUrl playUrl = (rewrite && *rewrite) ? (*rewrite)(url) : url;
        if (pinned) *pinned = url.isLocalFile() || playUrl != url;
        if (headers && playUrl == url) {
            NSMutableDictionary *h = [NSMutableDictionary dictionary];
            for (const auto &kv : headers(url))
                h[QString::fromLatin1(kv.first).toNSString()] = QString::fromLatin1(kv.second).toNSString();
            if (h.count) opts[kHeadersKey] = h;
        }
        AVURLAsset *asset = [AVURLAsset URLAssetWithURL:playUrl.toNSURL() options:opts];
        AVPlayerItem *item = [AVPlayerItem playerItemWithAsset:asset];
        item.audioTimePitchAlgorithm = AVAudioTimePitchAlgorithmSpectral;   // speed without pitch change
        return item;
    }

    // Load `url` into the slot (replaces whatever it held).
    void load(Slot &s, const QUrl &url, qint64 startMs)
    {
        detachItem(s);
        s.url = url;
        s.loaded = false;
        s.pendingStart = startMs > 0 ? startMs : -1;
        s.seeking = 0;
        AVPlayerItem *item = makeItem(url, &s.pinned);
        s.item = item;
        Slot *sp = &s;
        auto alivePtr = alive;
        AvPlayerAudioOutput::Impl *self = this;
        [item addObserver:s.obs forKeyPath:@"status" options:NSKeyValueObservingOptionNew context:nil];
        s.endToken = [[NSNotificationCenter defaultCenter]
            addObserverForName:AVPlayerItemDidPlayToEndTimeNotification
                        object:item
                         queue:[NSOperationQueue mainQueue]
                    usingBlock:^(NSNotification *) {
            if (!*alivePtr) return;
            if (self->isActive(sp)) emit self->q->finished();
        }];
        [s.player replaceCurrentItemWithPlayerItem:item];
        applyOutput(s);
    }

    void applyOutput(Slot &s)
    {
        s.player.volume = float(volume);
        s.player.muted = muted;
        s.player.defaultRate = float(rate);
    }

    void seekSlot(Slot &s, qint64 ms, bool thenPlay)
    {
        ++s.seeking;
        Slot *sp = &s;
        auto alivePtr = alive;
        AvPlayerAudioOutput::Impl *self = this;
        AVPlayerItem *item = s.item;
        const CMTime t = CMTimeMakeWithSeconds(double(ms) / 1000.0, 1000);
        [s.player seekToTime:t toleranceBefore:kCMTimeZero toleranceAfter:kCMTimeZero
           completionHandler:^(BOOL finished) {
            dispatch_async(dispatch_get_main_queue(), ^{
                if (!*alivePtr || sp->item != item) return;
                if (sp->seeking > 0) --sp->seeking;
                if (sp->seeking == 0 && self->isActive(sp)) emit self->q->positionChanged(self->q->positionMs());
                (void)finished;
            });
        }];
        if (thenPlay) startPlayback(s);
    }

    void startPlayback(Slot &s)
    {
        if (!AudioSessionIos::instance().activate()) {
            // A phone call or another app holds the session: do not pretend to play (the controller shows the error and stops).
            s.wantPlay = false;
            [s.player pause];
            emit q->bufferingChanged(false);
            emit q->errorOccurred(QStringLiteral("Could not start the audio session (is a call active?)"));
            return;
        }
        s.player.rate = float(rate);   // starts playback at the requested speed (defaultRate alone does not)
    }

    void onItemStatus(Slot &s)
    {
        if (!s.item) return;
        const bool act = isActive(&s);
        switch (s.item.status) {
        case AVPlayerItemStatusReadyToPlay:
            if (s.loaded) return;
            s.loaded = true;
            if (act) emit q->bufferingChanged(false);
            if (s.pendingStart >= 0) {
                const qint64 at = s.pendingStart;
                s.pendingStart = -1;
                seekSlot(s, at, s.wantPlay);
            } else if (s.wantPlay) {
                startPlayback(s);
            }
            break;
        case AVPlayerItemStatusFailed: {
            if (!act) break;
            NSError *e = s.item.error;
            NSError *under = e.userInfo[NSUnderlyingErrorKey];
            NSURL *fu = e.userInfo[NSURLErrorFailingURLErrorKey] ?: under.userInfo[NSURLErrorFailingURLErrorKey];
            if (fu) qWarning("avplayer: failed url scheme=%s host=%s keys=%s", fu.scheme.UTF8String, fu.host.UTF8String,
                             [[e.userInfo allKeys] componentsJoinedByString:@","].UTF8String);
            NSString *msg = [NSString stringWithFormat:@"%@ (%@ %ld%@)", e.localizedDescription ?: @"playback failed", e.domain, (long)e.code,
                             under ? [NSString stringWithFormat:@", %@ %ld", under.domain, (long)under.code] : @""];
            emit q->bufferingChanged(false);
            emit q->errorOccurred(QString::fromNSString(msg));
            break;
        }
        default:
            break;
        }
    }

    void onTimeControl(Slot &s)
    {
        if (!isActive(&s) || !s.item) return;
        // Waiting to play at the requested rate is "buffering"; a user pause is not.
        const bool waiting = s.player.timeControlStatus == AVPlayerTimeControlStatusWaitingToPlayAtSpecifiedRate && s.wantPlay;
        if (s.loaded || waiting) emit q->bufferingChanged(waiting);
    }
};

AvPlayerAudioOutput::AvPlayerAudioOutput(QObject *parent) : IAudioOutput(parent), d(new Impl)
{
    d->q = this;
    d->rewrite = &rewrite_;
    d->init();
}

AvPlayerAudioOutput::~AvPlayerAudioOutput() { d->shutdown(); }

void AvPlayerAudioOutput::setHeaderProvider(HeaderProvider p) { d->headers = std::move(p); }

void AvPlayerAudioOutput::setSource(const QUrl &url, qint64 startMs)
{
    Impl::Slot &sb = d->standby();
    if (!url.isEmpty() && sb.url == url && sb.loaded) {
        // Preloaded: swap, retire the old player.
        d->clear(d->act());
        d->active = 1 - d->active;
        Impl::Slot &s = d->act();
        s.wantPlay = false;
        d->applyOutput(s);
        if (startMs > 0) d->seekSlot(s, startMs, false);
        emit bufferingChanged(false);
        return;
    }
    Impl::Slot &s = d->act();
    s.wantPlay = false;
    [s.player pause];
    d->load(s, url, startMs);
    emit bufferingChanged(true);
}

void AvPlayerAudioOutput::preload(const QUrl &url)
{
    Impl::Slot &s = d->standby();
    if (s.url == url) return;
    s.wantPlay = false;
    [s.player pause];
    d->load(s, url, -1);
}

void AvPlayerAudioOutput::play()
{
    Impl::Slot &s = d->act();
    s.wantPlay = true;
    if (!s.item) return;
    // Before the item is ready (or while the start position is still pending) the status handler starts playback.
    if (s.loaded && s.pendingStart < 0) d->startPlayback(s);
    else emit bufferingChanged(true);
}

void AvPlayerAudioOutput::pause()
{
    Impl::Slot &s = d->act();
    s.wantPlay = false;
    [s.player pause];
}

void AvPlayerAudioOutput::seek(qint64 ms)
{
    Impl::Slot &s = d->act();
    if (!s.item) return;
    if (s.loaded) d->seekSlot(s, ms, false);
    else s.pendingStart = ms;
}

void AvPlayerAudioOutput::setRate(double rate)
{
    d->rate = rate;
    for (auto &s : d->slotArr) {
        s.player.defaultRate = float(rate);
        if (s.wantPlay && s.loaded && s.pendingStart < 0 && s.player.rate > 0) s.player.rate = float(rate);
    }
}

void AvPlayerAudioOutput::setVolume(double linear)
{
    d->volume = linear;
    for (auto &s : d->slotArr) s.player.volume = float(linear);
}

void AvPlayerAudioOutput::setMuted(bool muted)
{
    d->muted = muted;
    for (auto &s : d->slotArr) s.player.muted = muted;
}

void AvPlayerAudioOutput::stop()
{
    for (auto &s : d->slotArr) d->clear(s);
    AudioSessionIos::instance().deactivate();   // nothing is loaded: let other apps resume (R3P-14)
}

qint64 AvPlayerAudioOutput::positionMs() const
{
    const Impl::Slot &s = d->slotArr[d->active];
    if (!s.item) return 0;
    const CMTime t = s.player.currentTime;
    return CMTIME_IS_NUMERIC(t) ? qint64(std::llround(CMTimeGetSeconds(t) * 1000.0)) : 0;
}

void AvPlayerAudioOutput::rebuildPlayers(qint64 knownPositionMs)
{
    Impl::Slot &a = d->act();
    const QUrl url = a.url;
    const bool play = a.wantPlay;
    // The players are dead when this runs: what they report is not to be trusted. The controller knows the position.
    const qint64 at = knownPositionMs >= 0 ? knownPositionMs : (a.item && a.loaded) ? positionMs() : a.pendingStart;
    d->shutdown();                                  // observers off, old players dropped
    for (Impl::Slot &s : d->slotArr) { s.player = nil; s.obs = nil; s.url = QUrl(); }
    d->alive = std::make_shared<bool>(true);        // blocks queued for the old players stay inert
    d->active = 0;
    d->init();
    setRate(d->rate);
    setVolume(d->volume);
    setMuted(d->muted);
    if (url.isEmpty()) return;
    Impl::Slot &s = d->act();
    d->load(s, url, at);
    s.wantPlay = play;
    qInfo("avplayer: rebuilt players, resume at %lld ms, play=%d rate=%.2f volume=%.2f muted=%d", (long long)at, int(play), d->rate,
          d->volume, int(d->muted));
    emit bufferingChanged(true);
}

void AvPlayerAudioOutput::refreshHeaders()
{
    for (int i = 0; i < 2; ++i) {
        Impl::Slot &s = d->slotArr[i];
        if (s.url.isEmpty() || !s.item || s.pinned) continue;   // through the relay or a local file: the reload would only cost a gap
        const qint64 at = s.loaded ? positionMs() : s.pendingStart;
        const bool play = s.wantPlay;
        const QUrl url = s.url;
        [s.player pause];
        d->load(s, url, i == d->active ? at : -1);
        s.wantPlay = play;
    }
}

} // namespace abp
