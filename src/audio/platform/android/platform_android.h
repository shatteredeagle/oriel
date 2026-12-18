// SPDX-License-Identifier: MIT
// Factories for the Android audio back end (Media3 in the playback service process).
// Android only; the implementations live in media3output.cpp and mediasession_android.cpp.
#pragma once
#include <QObject>

#include "audiooutput.h"
#include "platform/mediasession.h"

namespace abp {
class PlayerController;
}

namespace abp::android {

// IAudioOutput over ExoPlayer (JNI to org.oriel.PlayerBridge). Never nullptr.
IAudioOutput *createMedia3AudioOutput(QObject *parent);
// IPlatformMediaSession over BookPlayer / the Media3 session (JNI). Never nullptr.
IPlatformMediaSession *createAndroidMediaSession(QObject *parent);

// True while a UI client is connected and visible: ExoPlayer reports the position every 250 ms, else every second.
void setUiClientVisible(bool visible);
// Chapters of `player`'s book become the queue shown by the notification and the car. The session finds a
// PlayerController among its parent's children on start(); call this only when it lives elsewhere.
void attachPlayerToSession(IPlatformMediaSession *session, PlayerController *player);

} // namespace abp::android
