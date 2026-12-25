// SPDX-License-Identifier: MIT
// IPlatformMediaSession for Android: pushes metadata, state and position into org.oriel.BookPlayer (the Player
// the Media3 session wraps) and turns its commands (notification, lock screen, headset, car) into the
// interface's request signals. Art only from a local file.
#pragma once
#include "platform/mediasession.h"

#include <QPointer>

namespace abp {
class PlayerController;
}

namespace abp::android {

class AndroidMediaSession : public IPlatformMediaSession {
    Q_OBJECT
public:
    explicit AndroidMediaSession(QObject *parent = nullptr);
    ~AndroidMediaSession() override;

    bool start() override;
    void updateMetadata(const MediaMetadata &m) override;
    void updatePlayback(PlaybackStatus s, double rate) override;
    void updatePosition(double absSec) override;
    void notifySeeked(double absSec) override;
    void setCapabilities(bool canGoNext, bool canGoPrevious) override;

    // Chapters of the player's book become the queue the car and notification show. start() finds the
    // PlayerController among the parent's children by itself; call this when it lives elsewhere.
    void attachPlayer(PlayerController *player);

private:
    void playWhenParked();
    void cancelParkedPlay();
    QPointer<QObject> parkedPlay_;
    void pushChapters();
    void pushBookId();
    void pushSleep();
    void pushError();
    int lastSleepKey_ = -1;
    QPointer<PlayerController> player_;
    bool started_ = false;
};

} // namespace abp::android
