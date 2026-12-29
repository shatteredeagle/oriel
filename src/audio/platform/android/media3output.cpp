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

// ExoPlayer reads with its own data source (no Qt): hand it the gateway headers the url's host needs, or clear them.
void Media3AudioOutput::pushHeaders(const QUrl &url)
{
    QString id, secret, session, bearer;
    lastUrl_ = url;
    if (headers_)
        for (const auto &h : headers_(url)) {
            if (h.first.compare("X-Oriel-Session", Qt::CaseInsensitive) == 0) session = QString::fromLatin1(h.second);
            if (h.first.compare("CF-Access-Client-Id", Qt::CaseInsensitive) == 0) id = QString::fromLatin1(h.second);
            else if (h.first.compare("CF-Access-Client-Secret", Qt::CaseInsensitive) == 0) secret = QString::fromLatin1(h.second);
            // The current access token (R3P-2): the urls carry the one from when the book was loaded. Never logged.
            else if (h.first.compare("Authorization", Qt::CaseInsensitive) == 0 && h.second.startsWith("Bearer "))
                bearer = QString::fromLatin1(h.second.mid(7));
        }
    QJniObject::callStaticMethod<void>(kBridge, "setAccessHeaders", "(Ljava/lang/String;Ljava/lang/String;)V",
                                       QJniObject::fromString(id).object<jstring>(), QJniObject::fromString(secret).object<jstring>());
    QJniObject::callStaticMethod<void>(kBridge, "setBearer", "(Ljava/lang/String;)V", QJniObject::fromString(bearer).object<jstring>());
    // The Oriel gateway session goes in a header too (never in the url): Media3 can send one.
    QJniObject::callStaticMethod<void>(kBridge, "setGatewaySession", "(Ljava/lang/String;)V", QJniObject::fromString(session).object<jstring>());
}

void Media3AudioOutput::setSource(const QUrl &url, qint64 startMs)
{
    pushHeaders(url);
    positionMs_ = startMs;
    const int gen = ++sourceGen_;
    detail::setSourceGeneration(gen);   // before the call: reports of the previous source are stale from here on
    QJniObject::callStaticMethod<void>(kBridge, "setSource", "(Ljava/lang/String;JI)V",
                                       QJniObject::fromString(url.toString(QUrl::FullyEncoded)).object<jstring>(), jlong(startMs), jint(gen));
}

void Media3AudioOutput::preload(const QUrl &url)
{
    if (url.isEmpty()) return;
    pushHeaders(url);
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

void Media3AudioOutput::setPauseOnUnplug(bool on)
{
    QJniObject::callStaticMethod<void>(kBridge, "setPauseOnUnplug", "(Z)V", jboolean(on));
}

void Media3AudioOutput::setVolume(double linear)
{
    QJniObject::callStaticMethod<void>(kBridge, "setVolume", "(F)V", jfloat(linear));
}

void Media3AudioOutput::setMuted(bool muted)
{
    QJniObject::callStaticMethod<void>(kBridge, "setMuted", "(Z)V", jboolean(muted));
}

void Media3AudioOutput::setEqProfile(const eq::EqProfile &profile)
{
    callString("setEq", eq::toWire(profile));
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
