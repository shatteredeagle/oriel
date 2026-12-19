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

#import <AppKit/AppKit.h>
#import <MediaPlayer/MediaPlayer.h>

namespace abp {

namespace {
NSString *ns(const QString &s) { return s.toNSString(); }

NSImage *toNSImage(const QImage &img)
{
    if (img.isNull()) return nil;
    CGImageRef cg = img.toCGImage();
    if (!cg) return nil;
    NSImage *out = [[NSImage alloc] initWithCGImage:cg size:NSMakeSize(img.width(), img.height())];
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
    NSImage *artwork = nil;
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
            NSImage *img = artwork;
            info[MPMediaItemPropertyArtwork] =
                [[MPMediaItemArtwork alloc] initWithBoundsSize:img.size
                                                requestHandler:^NSImage *(CGSize) { return img; }];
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

    cc.skipForwardCommand.preferredIntervals = @[ @30 ];
    cc.skipBackwardCommand.preferredIntervals = @[ @30 ];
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

    // Rate changes come from the app UI only; the OS command is left disabled.
    cc.changePlaybackRateCommand.enabled = NO;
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

void MacMediaSession::setCapabilities(bool canGoNext, bool canGoPrevious)
{
    if (!d->started) return;
    MPRemoteCommandCenter *cc = [MPRemoteCommandCenter sharedCommandCenter];
    cc.nextTrackCommand.enabled = canGoNext;
    cc.previousTrackCommand.enabled = canGoPrevious;
}

} // namespace abp
