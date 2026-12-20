// SPDX-License-Identifier: MIT
// macOS and iOS media session: MPNowPlayingInfoCenter + MPRemoteCommandCenter.
// Objective-C++ (mediasession_mac.mm); only compiled on Apple platforms.
#pragma once
#include "../mediasession.h"
#include <memory>

namespace abp {

class MacMediaSession : public IPlatformMediaSession {
    Q_OBJECT
public:
    explicit MacMediaSession(QObject *parent = nullptr);
    ~MacMediaSession() override;
    bool start() override;
    void updateMetadata(const MediaMetadata &m) override;
    void updatePlayback(PlaybackStatus s, double rate) override;
    void updatePosition(double absSec) override;
    void notifySeeked(double absSec) override;
    void setCapabilities(bool canGoNext, bool canGoPrevious) override;
    void setSkipIntervals(double backSec, double forwardSec) override;

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

} // namespace abp
