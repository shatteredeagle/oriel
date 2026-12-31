// SPDX-License-Identifier: MIT
// RoutingAudioOutput: the one IAudioOutput PlayerController sees when casting is possible. It forwards every call to the active
// output (this device's own, or the cast device) and relays only the active output's signals. A route change stops the old output,
// reports the old output's position through routeChanged(), and PlayerController reloads the file on the new one.
#pragma once
#include "audiooutput.h"

namespace abp::cast {

class CastAudioOutput;

class RoutingAudioOutput : public abp::IAudioOutput {
    Q_OBJECT
public:
    // Neither output is owned: the caller (OrielCore) parents them. `local` is the platform output.
    RoutingAudioOutput(abp::IAudioOutput *local, CastAudioOutput *cast, QObject *parent = nullptr);

    bool casting() const { return m_active == m_castBase; }
    abp::IAudioOutput *local() const { return m_local; }
    CastAudioOutput *cast() const { return m_cast; }

    // The device is connected: playback moves there at the current position, keeping play or pause.
    void routeToCast();
    // Back to this device. keepPlaying false (a lost device): the player pauses first, nothing starts by surprise.
    void routeToLocal(bool keepPlaying);

    void setSource(const QUrl &url, qint64 startMs) override { m_active->setSource(url, startMs); }
    void preload(const QUrl &url) override { m_active->preload(url); }
    void play() override { m_active->play(); }
    void pause() override { m_active->pause(); }
    void seek(qint64 ms) override { m_active->seek(ms); }
    void setRate(double rate) override { m_active->setRate(rate); }
    void setVolume(double linear) override { m_local->setVolume(linear); m_castBase->setVolume(linear); }
    void setMuted(bool muted) override { m_local->setMuted(muted); m_castBase->setMuted(muted); }
    void stop() override { m_active->stop(); }
    qint64 positionMs() const override { return m_active->positionMs(); }
    void setEqProfile(const abp::eq::EqProfile &p) override { m_local->setEqProfile(p); m_castBase->setEqProfile(p); }
    bool supportsEq() const override { return m_local->supportsEq(); }
    double maxRate() const override { return m_active->maxRate(); }
    void userVolumeChanged(double linear) override { m_active->userVolumeChanged(linear); }

private:
    void relay(abp::IAudioOutput *from);

    abp::IAudioOutput *m_local;
    CastAudioOutput *m_cast;
    abp::IAudioOutput *m_castBase;   // m_cast as its base class, for comparisons
    abp::IAudioOutput *m_active;
};

} // namespace abp::cast
