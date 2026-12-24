// SPDX-License-Identifier: MIT
// THROWAWAY: stand-ins for S1's createMedia3AudioOutput / createAndroidMediaSession (A2_REAL_AUDIO=OFF).
#include "audio/audiooutput.h"
#include "audio/platform/android/platform_android.h"
#include "audio/platform/mediasession.h"

namespace {
class StubOutput : public abp::IAudioOutput {
public:
    using IAudioOutput::IAudioOutput;
    void setSource(const QUrl &, qint64 ms) override { m_pos = ms; }
    void preload(const QUrl &) override {}
    void play() override {}
    void pause() override {}
    void seek(qint64 ms) override { m_pos = ms; }
    void setRate(double) override {}
    void setVolume(double) override {}
    void setMuted(bool) override {}
    void stop() override {}
    qint64 positionMs() const override { return m_pos; }
private:
    qint64 m_pos = 0;
};
class StubSession : public abp::IPlatformMediaSession {
public:
    using IPlatformMediaSession::IPlatformMediaSession;
    bool start() override { return true; }
    void updateMetadata(const abp::MediaMetadata &) override {}
    void updatePlayback(abp::PlaybackStatus, double) override {}
    void updatePosition(double) override {}
    void notifySeeked(double) override {}
    void setCapabilities(bool, bool) override {}
};
}

namespace abp::android {
IAudioOutput *createMedia3AudioOutput(QObject *parent) { return new StubOutput(parent); }
IPlatformMediaSession *createAndroidMediaSession(QObject *parent) { return new StubSession(parent); }
}
