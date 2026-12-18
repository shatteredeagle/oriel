// SPDX-License-Identifier: MIT
#include "media3output.h"
#include "jni_bridge.h"
#include "platform_android.h"

#include <QJniObject>

namespace abp::android {

namespace {
constexpr const char *kBridge = "org/oriel/PlayerBridge";

// Every call posts to the Android main looper on the Java side and returns at once.
void callVoid(const char *method)
{
    QJniObject::callStaticMethod<void>(kBridge, method, "()V");
}
void callString(const char *method, const QString &s)
{
    QJniObject::callStaticMethod<void>(kBridge, method, "(Ljava/lang/String;)V", QJniObject::fromString(s).object<jstring>());
}
} // namespace

Media3AudioOutput::Media3AudioOutput(QObject *parent) : IAudioOutput(parent)
{
    detail::Relay *r = detail::relay();
    connect(r, &detail::Relay::position, this, [this](qint64 ms) {
        positionMs_ = ms;
        emit positionChanged(ms);
    }, Qt::QueuedConnection);
    connect(r, &detail::Relay::finished, this, &Media3AudioOutput::finished, Qt::QueuedConnection);
    connect(r, &detail::Relay::buffering, this, &Media3AudioOutput::bufferingChanged, Qt::QueuedConnection);
    connect(r, &detail::Relay::error, this, &Media3AudioOutput::errorOccurred, Qt::QueuedConnection);
}

Media3AudioOutput::~Media3AudioOutput() = default;

void Media3AudioOutput::setSource(const QUrl &url, qint64 startMs)
{
    positionMs_ = startMs;
    QJniObject::callStaticMethod<void>(kBridge, "setSource", "(Ljava/lang/String;J)V",
                                       QJniObject::fromString(url.toString(QUrl::FullyEncoded)).object<jstring>(), jlong(startMs));
}

void Media3AudioOutput::preload(const QUrl &url)
{
    if (url.isEmpty()) return;
    callString("preload", url.toString(QUrl::FullyEncoded));
}

void Media3AudioOutput::play() { callVoid("play"); }
void Media3AudioOutput::pause() { callVoid("pause"); }

void Media3AudioOutput::seek(qint64 ms)
{
    positionMs_ = ms;
    QJniObject::callStaticMethod<void>(kBridge, "seek", "(J)V", jlong(ms));
}

void Media3AudioOutput::setRate(double rate)
{
    QJniObject::callStaticMethod<void>(kBridge, "setRate", "(F)V", jfloat(rate));
}

void Media3AudioOutput::setVolume(double linear)
{
    QJniObject::callStaticMethod<void>(kBridge, "setVolume", "(F)V", jfloat(linear));
}

void Media3AudioOutput::setMuted(bool muted)
{
    QJniObject::callStaticMethod<void>(kBridge, "setMuted", "(Z)V", jboolean(muted));
}

void Media3AudioOutput::stop()
{
    positionMs_ = 0;
    callVoid("stop");
}

void Media3AudioOutput::setUiVisible(bool visible)
{
    QJniObject::callStaticMethod<void>(kBridge, "setUiVisible", "(Z)V", jboolean(visible));
}

IAudioOutput *createMedia3AudioOutput(QObject *parent) { return new Media3AudioOutput(parent); }

void setUiClientVisible(bool visible) { Media3AudioOutput::setUiVisible(visible); }

} // namespace abp::android
