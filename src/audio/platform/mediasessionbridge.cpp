// SPDX-License-Identifier: MIT
#include "mediasessionbridge.h"
#include "../playercontroller.h"
#include <QUrlQuery>

namespace abp {

MediaSessionBridge::MediaSessionBridge(PlayerController *p, IPlatformMediaSession *s, QObject *parent)
    : QObject(parent), p_(p), s_(s)
{
    // OS -> player
    connect(s_, &IPlatformMediaSession::playRequested, this, &MediaSessionBridge::startRequested);
    connect(s_, &IPlatformMediaSession::pauseRequested, p_, &PlayerController::pause);
    connect(s_, &IPlatformMediaSession::toggleRequested, this, [this] { if (p_->playing()) p_->pause(); else startRequested(); });
    connect(s_, &IPlatformMediaSession::stopRequested, p_, &PlayerController::pause);
    connect(s_, &IPlatformMediaSession::nextRequested, p_, &PlayerController::mediaNext);
    connect(s_, &IPlatformMediaSession::previousRequested, p_, &PlayerController::mediaPrevious);
    connect(s_, &IPlatformMediaSession::seekRequested, p_, &PlayerController::seek);
    connect(s_, &IPlatformMediaSession::seekByRequested, p_, &PlayerController::skip);
    connect(s_, &IPlatformMediaSession::volumeRequested, p_, &PlayerController::setVolume);
    connect(s_, &IPlatformMediaSession::rateRequested, p_, &PlayerController::setRate);
    connect(p_, &PlayerController::skipSecondsChanged, this, [this] { s_->setSkipIntervals(p_->skipBackSec(), p_->skipForwardSec()); });

    // player -> OS
    connect(p_, &PlayerController::metadataChanged, this, &MediaSessionBridge::pushMetadata);
    connect(p_, &PlayerController::chapterChanged, this, &MediaSessionBridge::pushMetadata);
    connect(p_, &PlayerController::durationChanged, this, &MediaSessionBridge::pushMetadata);
    connect(p_, &PlayerController::headsetModeChanged, this, &MediaSessionBridge::pushMetadata);
    connect(p_, &PlayerController::hasBookChanged, this, &MediaSessionBridge::pushPlayback);
    connect(p_, &PlayerController::playingChanged, this, &MediaSessionBridge::pushPlayback);
    connect(p_, &PlayerController::rateChanged, this, &MediaSessionBridge::pushPlayback);
    // Played to the very end: like the phone's session (setEnded), tell the OS the media is over, not merely paused.
    connect(p_, &PlayerController::bookFinished, this, [this] {
        s_->updatePlayback(PlaybackStatus::Stopped, p_->rate());
        s_->updatePosition(p_->positionSec());
    });
    connect(p_, &PlayerController::volumeChanged, this, &MediaSessionBridge::pushVolume);
    connect(p_, &PlayerController::mutedChanged, this, &MediaSessionBridge::pushVolume);
    connect(p_, &PlayerController::positionChanged, this, [this] { s_->updatePosition(p_->positionSec()); });
    connect(p_, &PlayerController::seeked, this, [this](double sec) {
        s_->updatePosition(sec);
        s_->notifySeeked(sec);
    });
    s_->setSkipIntervals(p_->skipBackSec(), p_->skipForwardSec());
    pushMetadata();
    pushPlayback();
    pushVolume();
}

void MediaSessionBridge::pushVolume() { s_->updateVolume(p_->muted() ? 0.0 : p_->volume()); }

void MediaSessionBridge::setArtUrlResolver(std::function<QUrl(const QUrl &)> r)
{
    resolver_ = std::move(r);
    pushMetadata();
}

bool MediaSessionBridge::isSafeArtUrl(const QUrl &u)
{
    if (!u.isValid() || u.isEmpty()) return false;
    if (u.isLocalFile()) return true;
    if (u.scheme() != QLatin1String("http") && u.scheme() != QLatin1String("https")) return false;
    if (!u.userInfo().isEmpty()) return false;
    const QUrlQuery q(u);
    for (const auto &kv : q.queryItems())
        if (kv.first.contains(QLatin1String("token"), Qt::CaseInsensitive)
            || kv.first.contains(QLatin1String("auth"), Qt::CaseInsensitive)
            || kv.first.contains(QLatin1String("key"), Qt::CaseInsensitive))
            return false;
    return true;
}

void MediaSessionBridge::pushMetadata()
{
    MediaMetadata m;
    if (p_->hasBook()) {
        m.title = p_->title();
        m.artist = p_->author();
        m.album = p_->title();
        m.chapterTitle = p_->chapterTitle();
        m.durationSec = p_->durationSec();
        const QUrl cover = resolver_ ? resolver_(p_->coverUrl()) : p_->coverUrl();
        if (isSafeArtUrl(cover)) m.artUrl = cover;
    }
    s_->updateMetadata(m);
    // In skip mode the next button always works (it seeks); in chapter mode only while there is a next chapter.
    const bool canNext = p_->hasBook() && (p_->headsetMode() == QLatin1String("skip") || p_->chapterIndex() + 1 < p_->chapterCount());
    s_->setCapabilities(canNext, p_->hasBook());
}

void MediaSessionBridge::startRequested()
{
    if (p_->atEnd()) return;   // a stray Play from a headset or a car must not restart a finished book (R3P-11); only the UI replays
    if (!p_->playing() && gate_ && gate_()) return;
    p_->play();
}

void MediaSessionBridge::pushPlayback()
{
    const PlaybackStatus st = !p_->hasBook() ? PlaybackStatus::Stopped
                              : p_->playing() ? PlaybackStatus::Playing : PlaybackStatus::Paused;
    s_->updatePlayback(st, p_->rate());
    s_->updatePosition(p_->positionSec());
}

} // namespace abp
