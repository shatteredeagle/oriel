// SPDX-License-Identifier: MIT
// Factories for the Android platform pieces (owned by the audio/Media3 lane; the core host links against these).
#pragma once
#include <QObject>

namespace abp {
class IAudioOutput;
class IPlatformMediaSession;
namespace android {
IAudioOutput *createMedia3AudioOutput(QObject *parent);
IPlatformMediaSession *createAndroidMediaSession(QObject *parent);
} // namespace android
} // namespace abp
