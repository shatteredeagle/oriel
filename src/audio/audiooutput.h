// SPDX-License-Identifier: MIT
// Narrow interface between PlayerController and the thing that actually makes
// sound. QtAudioOutput implements it with QMediaPlayer; tests use a fake.
#pragma once
#include <QObject>
#include <QUrl>
#include "eq/eqprofile.h"

namespace abp {

class IAudioOutput : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    ~IAudioOutput() override = default;

    // Load `url` and park at startMs. Does not start playback; call play().
    // If the url was handed to preload() earlier, the switch is gapless-ish.
    virtual void setSource(const QUrl &url, qint64 startMs) = 0;
    // Hint: this url plays next; warm it up in the background.
    virtual void preload(const QUrl &url) = 0;
    virtual void play() = 0;
    virtual void pause() = 0;
    virtual void seek(qint64 ms) = 0;            // within the current source
    virtual void setRate(double rate) = 0;       // pitch is preserved
    // Final output gain, 0..1, already shaped by the caller (user volume curve times sleep-timer
    // fade). The output applies it as is.
    virtual void setVolume(double linear) = 0;
    virtual void setMuted(bool muted) = 0;       // silences without touching the gain
    virtual void stop() = 0;                     // release the source
    virtual qint64 positionMs() const = 0;
    // The audiobook EQ (docs/eq.md). Called with the saved profile when the output is attached and on every change;
    // an Off profile (EqProfile::isOff) must switch the processing off. The default does nothing: QtAudioOutput (desktop)
    // has no EQ, and the iOS output will override it later.
    virtual void setEqProfile(const eq::EqProfile &profile) { Q_UNUSED(profile) }
    virtual bool supportsEq() const { return false; }   // true where setEqProfile does something (the UI hides the EQ otherwise)

    // Casting (docs/cast-design.md 5.5). Defaults describe a local output, which never emits the signals below.
    virtual double maxRate() const { return 3.0; }        // the fastest speed this output can do; the controller clamps to it
    // The user moved the volume slider (not the sleep-timer fade, not a book load). A remote output sets the DEVICE volume
    // from it; local outputs ignore it and use setVolume().
    virtual void userVolumeChanged(double linear) { Q_UNUSED(linear) }

signals:
    void positionChanged(qint64 ms);             // within the current source
    void finished();                             // current source reached its end
    void bufferingChanged(bool buffering);
    void errorOccurred(const QString &message);  // may contain urls: caller sanitises
    // A remote output only:
    void playStateChangedExternally(bool playing);   // someone else paused or resumed the device (remote, another app)
    void routeChanged(qint64 positionMs, bool keepPlaying);   // the active output changed: reload the file here at positionMs
    void notice(const QString &text);                // a one-line message for the user (never an error)
    void capabilitiesChanged();                      // maxRate() changed
};

} // namespace abp
