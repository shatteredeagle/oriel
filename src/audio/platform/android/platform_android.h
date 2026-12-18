// SPDX-License-Identifier: MIT
// Factories for the Android audio back end (Media3 in the playback service process).
// Android only; the implementations live in media3output.cpp and mediasession_android.cpp.
#pragma once
#include <QObject>

#include "audiooutput.h"
#include "platform/mediasession.h"

namespace abp::android {

// IAudioOutput over ExoPlayer (JNI to org.oriel.PlayerBridge). Never nullptr.
IAudioOutput *createMedia3AudioOutput(QObject *parent);
// IPlatformMediaSession over BookPlayer / the Media3 session (JNI). Never nullptr.
IPlatformMediaSession *createAndroidMediaSession(QObject *parent);

} // namespace abp::android
