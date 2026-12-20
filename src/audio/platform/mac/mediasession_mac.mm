// SPDX-License-Identifier: MIT
#include "mediasession_mac.h"

#include "api/request_gate.h"
#include <QFile>
#include <QImage>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QElapsedTimer>
#include <cmath>

#include <TargetConditionals.h>
#import <MediaPlayer/MediaPlayer.h>
#if TARGET_OS_IOS
// iOS (docs/ios/PLAN.md 3.4): the same calls as on macOS; the artwork is a UIImage and the lock screen / CarPlay get the
// skip intervals and the speed command. This file is compiled with ARC on iOS (packaging in src/audio/CMakeLists.txt).
#import <UIKit/UIKit.h>
typedef UIImage PlatformImage;
#else
#import <AppKit/AppKit.h>
typedef NSImage PlatformImage;
#endif

namespace abp {

namespace {
NSString *ns(const QString &s) { return s.toNSString(); }

PlatformImage *toNSImage(const QImage &img)
{
    if (img.isNull()) return nil;
    CGImageRef cg = img.toCGImage();
    if (!cg) return nil;
#if TARGET_OS_IOS
    PlatformImage *out = [[UIImage alloc] initWithCGImage:cg];
#else
    PlatformImage *out = [[NSImage alloc] initWithCGImage:cg size:NSMakeSize(img.width(), img.height())];
#endif
    CGImageRelease(cg);
    return out;
}
} // namespace

struct MacMediaSession::Impl {
    MacMediaSession *q = nullptr;
    bool started = false;
    MediaMetadata meta;
    PlaybackStatus status = PlaybackStatus::Stopped;
    double rate = 1.0;
    double position = 0;
    double pushedPosition = 0;     // position last given to the OS
    QElapsedTimer sincePush;       // wall time since that push
    PlatformImage *artwork = nil;
    double skipBack = 30, skipFwd = 30;
    QUrl artworkFor;
    QNetworkAccessManager *nam = nullptr;
    QPointer<QNetworkReply> artReply;
    std::vector<id> targets;       // command targets, removed in the destructor

    void publish()
    {
        if (!started) return;
        MPNowPlayingInfoCenter *c = [MPNowPlayingInfoCenter defaultCenter];
        if (status == PlaybackStatus::Stopped || meta.title.isEmpty()) {
            c.nowPlayingInfo = nil;
            c.playbackState = MPNowPlayingPlaybackStateStopped;
            return;
        }
        NSMutableDictionary *info = [NSMutableDictionary dictionary];
        // The chapter is the "track" title so lock screen / Control Center show where we are.
        const QString track = meta.chapterTitle.isEmpty() ? meta.title : meta.chapterTitle;
        info[MPMediaItemPropertyTitle] = ns(track);
        info[MPMediaItemPropertyArtist] = ns(meta.artist);
        info[MPMediaItemPropertyAlbumTitle] = ns(meta.album.isEmpty() ? meta.title : meta.album);
        if (meta.durationSec > 0) info[MPMediaItemPropertyPlaybackDuration] = @(meta.durationSec);
        info[MPNowPlayingInfoPropertyElapsedPlaybackTime] = @(position);
        info[MPNowPlayingInfoPropertyPlaybackRate] = @(status == PlaybackStatus::Playing ? rate : 0.0);
        info[MPNowPlayingInfoPropertyDefaultPlaybackRate] = @(1.0);
        info[MPNowPlayingInfoPropertyMediaType] = @(MPNowPlayingInfoMediaTypeAudio);
        if (artwork) {
            PlatformImage *img = artwork;
            info[MPMediaItemPropertyArtwork] =
                [[MPMediaItemArtwork alloc] initWithBoundsSize:img.size
                                                requestHandler:^PlatformImage *(CGSize) { return img; }];
        }
        c.nowPlayingInfo = info;
        c.playbackState = status == PlaybackStatus::Playing ? MPNowPlayingPlaybackStatePlaying
                                                            : MPNowPlayingPlaybackStatePaused;
        pushedPosition = position;
        sincePush.start();
    }

    void loadArtwork(const QUrl &u)
    {
        if (u == artworkFor) return;
        artworkFor = u;
        artwork = nil;
        if (artReply) { artReply->abort(); artReply.clear(); }
        if (u.isEmpty()) return;
        if (u.isLocalFile()) {
            artwork = toNSImage(QImage(u.toLocalFile()));
            return;
        }
        if (!nam) nam = abp::makeNam(q);
        QNetworkRequest req(u);
        req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        QNetworkReply *r = nam->get(req);
        artReply = r;
        QObject::connect(r, &QNetworkReply::finished, q, [this, r, u] {
            r->deleteLater();
            if (r->error() != QNetworkReply::NoError || u != artworkFor) return;
            artwork = toNSImage(QImage::fromData(r->readAll()));
            publish();
        });
    }
};

MacMediaSession::MacMediaSession(QObject *parent) : IPlatformMediaSession(parent), d(new Impl)
{
    d->q = this;
}

MacMediaSession::~MacMediaSession()
{
    if (d->started) {
        MPRemoteCommandCenter *cc = [MPRemoteCommandCenter sharedCommandCenter];
        for (MPRemoteCommand *cmd in @[cc.playCommand, cc.pauseCommand, cc.togglePlayPauseCommand,
                                       cc.stopCommand, cc.nextTrackCommand, cc.previousTrackCommand,
                                       cc.skipForwardCommand, cc.skipBackwardCommand,
                                       cc.changePlaybackPositionCommand, cc.changePlaybackRateCommand])
            for (id t : d->targets) [cmd removeTarget:t];
        [MPNowPlayingInfoCenter defaultCenter].nowPlayingInfo = nil;
        [MPNowPlayingInfoCenter defaultCenter].playbackState = MPNowPlayingPlaybackStateStopped;
    }
}

bool MacMediaSession::start()
{
    if (d->started) return true;
    MPRemoteCommandCenter *cc = [MPRemoteCommandCenter sharedCommandCenter];
    if (!cc) return false;
    QPointer<MacMediaSession> self(this);
    // Handlers can run on a non-Qt thread: always hop to our thread, queued.
    auto post = [self](std::function<void(MacMediaSession *)> f) {
        if (!self) return;
        QMetaObject::invokeMethod(self.data(), [self, f] { if (self) f(self.data()); }, Qt::QueuedConnection);
    };
    auto add = [&](MPRemoteCommand *cmd, std::function<void(MacMediaSession *)> f) {
        cmd.enabled = YES;
        // The block must own its copy of `post`: inside this [&] lambda `post` is a reference to start()'s stack slot,
        // and a block that names it stores that pointer, which dangles once start() returns (crash on the first
        // media key / Now Playing command, intermittent depending on what reused the stack).
        const auto postCopy = post;
        id t = [cmd addTargetWithHandler:^MPRemoteCommandHandlerStatus(MPRemoteCommandEvent *) {
            postCopy(f);
            return MPRemoteCommandHandlerStatusSuccess;
        }];
        d->targets.push_back(t);
    };
    add(cc.playCommand, [](MacMediaSession *s) { emit s->playRequested(); });
    add(cc.pauseCommand, [](MacMediaSession *s) { emit s->pauseRequested(); });
    add(cc.togglePlayPauseCommand, [](MacMediaSession *s) { emit s->toggleRequested(); });
    add(cc.stopCommand, [](MacMediaSession *s) { emit s->stopRequested(); });
    add(cc.nextTrackCommand, [](MacMediaSession *s) { emit s->nextRequested(); });
    add(cc.previousTrackCommand, [](MacMediaSession *s) { emit s->previousRequested(); });

    cc.skipForwardCommand.preferredIntervals = @[ @(d->skipFwd) ];
    cc.skipBackwardCommand.preferredIntervals = @[ @(d->skipBack) ];
    for (MPSkipIntervalCommand *cmd in @[ cc.skipForwardCommand, cc.skipBackwardCommand ]) {
        const bool fwd = cmd == cc.skipForwardCommand;
        cmd.enabled = YES;
        id t = [cmd addTargetWithHandler:^MPRemoteCommandHandlerStatus(MPRemoteCommandEvent *ev) {
            const double iv = [(MPSkipIntervalCommandEvent *)ev interval];
            post([fwd, iv](MacMediaSession *s) { emit s->seekByRequested(fwd ? iv : -iv); });
            return MPRemoteCommandHandlerStatusSuccess;
        }];
        d->targets.push_back(t);
    }

    cc.changePlaybackPositionCommand.enabled = YES;
    id t = [cc.changePlaybackPositionCommand addTargetWithHandler:^MPRemoteCommandHandlerStatus(MPRemoteCommandEvent *ev) {
        const double pos = [(MPChangePlaybackPositionCommandEvent *)ev positionTime];
        post([pos](MacMediaSession *s) { emit s->seekRequested(pos); });
        return MPRemoteCommandHandlerStatusSuccess;
    }];
    d->targets.push_back(t);

#if TARGET_OS_IOS
    // The lock screen and CarPlay can show a speed control: enable it with the speeds the app offers.
    cc.changePlaybackRateCommand.supportedPlaybackRates = @[ @0.75, @1.0, @1.25, @1.5, @1.75, @2.0 ];
    cc.changePlaybackRateCommand.enabled = YES;
    id tr = [cc.changePlaybackRateCommand addTargetWithHandler:^MPRemoteCommandHandlerStatus(MPRemoteCommandEvent *ev) {
        const double r = [(MPChangePlaybackRateCommandEvent *)ev playbackRate];
        post([r](MacMediaSession *s) { emit s->rateRequested(r); });
        return MPRemoteCommandHandlerStatusSuccess;
    }];
    d->targets.push_back(tr);
#else
    // Rate changes come from the app UI only; the OS command is left disabled.
    cc.changePlaybackRateCommand.enabled = NO;
#endif
    // Not meaningful for a book player.
    cc.likeCommand.enabled = NO;
    cc.dislikeCommand.enabled = NO;
    cc.bookmarkCommand.enabled = NO;
    cc.seekForwardCommand.enabled = NO;
    cc.seekBackwardCommand.enabled = NO;
    cc.nextTrackCommand.enabled = NO;      // enabled by setCapabilities
    cc.previousTrackCommand.enabled = NO;

    d->started = true;
    d->publish();
    return true;
}

void MacMediaSession::updateMetadata(const MediaMetadata &m)
{
    d->meta = m;
    d->loadArtwork(m.artUrl);
    d->publish();
}

void MacMediaSession::updatePlayback(PlaybackStatus s, double rate)
{
    d->status = s;
    d->rate = rate > 0 ? rate : 1.0;
    d->publish();
}

void MacMediaSession::updatePosition(double absSec)
{
    d->position = absSec;
    if (!d->started || d->status != PlaybackStatus::Playing || !d->sincePush.isValid()) return;
    // The OS extrapolates from elapsed + rate; only re-publish when it has drifted.
    const double expected = d->pushedPosition + d->sincePush.elapsed() / 1000.0 * d->rate;
    if (std::fabs(expected - absSec) > 2.0) d->publish();
}

void MacMediaSession::notifySeeked(double absSec)
{
    d->position = absSec;
    d->publish();
}

void MacMediaSession::setSkipIntervals(double backSec, double forwardSec)
{
    if (backSec > 0) d->skipBack = backSec;
    if (forwardSec > 0) d->skipFwd = forwardSec;
    if (!d->started) return;
    MPRemoteCommandCenter *cc = [MPRemoteCommandCenter sharedCommandCenter];
    cc.skipBackwardCommand.preferredIntervals = @[ @(d->skipBack) ];
    cc.skipForwardCommand.preferredIntervals = @[ @(d->skipFwd) ];
}

void MacMediaSession::setCapabilities(bool canGoNext, bool canGoPrevious)
{
    if (!d->started) return;
    MPRemoteCommandCenter *cc = [MPRemoteCommandCenter sharedCommandCenter];
    cc.nextTrackCommand.enabled = canGoNext;
    cc.previousTrackCommand.enabled = canGoPrevious;
}

} // namespace abp
