// SPDX-License-Identifier: MIT
// IAudioOutput over ExoPlayer in the Android playback service (org.oriel.PlayerBridge), through JNI.
// See docs/mobile/android-design.md section 5.2 and its "As built" notes.
#pragma once
#include "audiooutput.h"
#include <QByteArray>
#include <QPair>
#include <functional>

namespace abp::android {

class Media3AudioOutput : public IAudioOutput {
    Q_OBJECT
public:
    explicit Media3AudioOutput(QObject *parent = nullptr);
    ~Media3AudioOutput() override;

    void setSource(const QUrl &url, qint64 startMs) override;
    void preload(const QUrl &url) override;
    void play() override;
    void pause() override;
    void seek(qint64 ms) override;
    void setRate(double rate) override;
    void setVolume(double linear) override;
    // Pause when the audio route turns noisy (headphones, Bluetooth or USB audio unplugged): Media3 does it, see PlayerBridge.
    void setPauseOnUnplug(bool on);
    void setMuted(bool muted) override;
    // The audiobook EQ: the profile in wire form to PlayerBridge.setEq, applied live in the Java AudioProcessor (docs/eq.md).
    void setEqProfile(const eq::EqProfile &profile) override;
    bool supportsEq() const override { return true; }
    void stop() override;
    qint64 positionMs() const override { return positionMs_; }

    // The request headers (the Cloudflare Access service token) for a url, pushed to ExoPlayer's data source before each source.
    using HeaderProvider = std::function<QList<QPair<QByteArray, QByteArray>>(const QUrl &)>;
    void setHeaderProvider(HeaderProvider p) { headers_ = std::move(p); }

    // True while a UI client is connected and visible: position reports every 250 ms instead of 1 s.
    static void setUiVisible(bool visible);
    // The gateway session rolled (every ~30 min): hand the new X-Oriel-Session to ExoPlayer's data source (later range requests use it).
    void refreshHeaders() { if (!lastUrl_.isEmpty()) pushHeaders(lastUrl_); }

private:
    void pushHeaders(const QUrl &url);
    HeaderProvider headers_;
    QUrl lastUrl_;
    qint64 positionMs_ = 0;
    int sourceGen_ = 0;   // bumped by every setSource; Java echoes it with each position and finish report
};

} // namespace abp::android
