// SPDX-License-Identifier: MIT
#include "audiosession_ios.h"

#include <QPointer>
#include <TargetConditionals.h>

#import <AVFoundation/AVFoundation.h>

namespace abp {

AudioSessionIos &AudioSessionIos::instance()
{
    static AudioSessionIos s;
    return s;
}

AudioSessionIos::AudioSessionIos() : QObject(nullptr) {}

#if TARGET_OS_IOS

void AudioSessionIos::configure()
{
    AVAudioSession *s = [AVAudioSession sharedInstance];
    NSError *err = nil;
    // LongFormAudio: AirPlay 2 and Bluetooth treat the app as a long-form player (audiobooks, podcasts).
    if (![s setCategory:AVAudioSessionCategoryPlayback mode:AVAudioSessionModeSpokenAudio
         routeSharingPolicy:AVAudioSessionRouteSharingPolicyLongFormAudio options:0 error:&err])
        qWarning("audio session: setCategory failed: %s", qPrintable(QString::fromNSString(err.localizedDescription)));

    if (m_observing) return;
    m_observing = true;
    QPointer<AudioSessionIos> self(this);
    NSNotificationCenter *nc = [NSNotificationCenter defaultCenter];
    NSOperationQueue *main = [NSOperationQueue mainQueue];
    [nc addObserverForName:AVAudioSessionInterruptionNotification object:nil queue:main usingBlock:^(NSNotification *n) {
        if (!self) return;
        const auto type = AVAudioSessionInterruptionType([n.userInfo[AVAudioSessionInterruptionTypeKey] unsignedIntegerValue]);
        if (type == AVAudioSessionInterruptionTypeBegan) {
            emit self->interruptionBegan();
        } else {
            const auto opts = AVAudioSessionInterruptionOptions([n.userInfo[AVAudioSessionInterruptionOptionKey] unsignedIntegerValue]);
            emit self->interruptionEnded((opts & AVAudioSessionInterruptionOptionShouldResume) != 0);
        }
    }];
    [nc addObserverForName:AVAudioSessionRouteChangeNotification object:nil queue:main usingBlock:^(NSNotification *n) {
        if (!self) return;
        const auto reason = AVAudioSessionRouteChangeReason([n.userInfo[AVAudioSessionRouteChangeReasonKey] unsignedIntegerValue]);
        if (reason == AVAudioSessionRouteChangeReasonOldDeviceUnavailable) emit self->routeLost();
    }];
    [nc addObserverForName:AVAudioSessionMediaServicesWereResetNotification object:nil queue:main usingBlock:^(NSNotification *) {
        if (!self) return;
        emit self->mediaServicesReset();
    }];
}

bool AudioSessionIos::activate()
{
    configure();
    NSError *err = nil;
    const BOOL ok = [[AVAudioSession sharedInstance] setActive:YES error:&err];
    if (!ok) qWarning("audio session: activate failed: %s", qPrintable(QString::fromNSString(err.localizedDescription)));
    return ok;
}

void AudioSessionIos::deactivate()
{
    [[AVAudioSession sharedInstance] setActive:NO withOptions:AVAudioSessionSetActiveOptionNotifyOthersOnDeactivation error:nil];
}

bool AudioSessionIos::isOtherAudioPlaying() const { return [AVAudioSession sharedInstance].otherAudioPlaying; }

QString AudioSessionIos::describe() const
{
    AVAudioSession *s = [AVAudioSession sharedInstance];
    return QString::fromNSString(s.category) + QLatin1Char('/') + QString::fromNSString(s.mode);
}

#else   // macOS (tests): no audio session

void AudioSessionIos::configure() {}
bool AudioSessionIos::activate() { return true; }
void AudioSessionIos::deactivate() {}
bool AudioSessionIos::isOtherAudioPlaying() const { return false; }
QString AudioSessionIos::describe() const { return QStringLiteral("none (not iOS)"); }

#endif

} // namespace abp
