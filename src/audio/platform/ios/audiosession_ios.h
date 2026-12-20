// SPDX-License-Identifier: MIT
// The app's AVAudioSession (docs/ios/PLAN.md 3.3): category playback, mode spoken audio, interruption and route-change
// observers. The audio output activates it when playback starts; OrielCore connects the signals to the player.
// Inert stub on non-iOS Apple targets (the macOS test build has no AVAudioSession).
#pragma once
#include <QObject>
#include <QString>

namespace abp {

class AudioSessionIos : public QObject {
    Q_OBJECT
public:
    static AudioSessionIos &instance();
    // Category playback + spoken audio + long-form routing. Idempotent; called at start-up and before each playback.
    void configure();
    // configure() and setActive(YES); returns false when the system refused (a phone call is active, for example).
    bool activate();
    // setActive(NO) with the "notify others" option: other apps (music, navigation) get their audio back.
    void deactivate();
    bool isOtherAudioPlaying() const;
    // Category/mode as text for the diagnostics log, e.g. "AVAudioSessionCategoryPlayback/AVAudioSessionModeSpokenAudio".
    QString describe() const;

signals:
    void interruptionBegan();
    void interruptionEnded(bool shouldResume);
    void routeLost();            // headphones unplugged, Bluetooth gone: the route became "noisy"
    void mediaServicesReset();   // the audio daemon restarted: players must be rebuilt

private:
    AudioSessionIos();
    bool m_observing = false;
};

} // namespace abp
