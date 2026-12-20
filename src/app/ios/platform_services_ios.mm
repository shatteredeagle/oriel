// SPDX-License-Identifier: MIT
// iOS side of PlatformServices (docs/ios/PLAN.md 3.3): Dynamic Type factor, keep-screen-on, Settings link and the short
// background task that lets the last sync finish. Compiled with ARC.
#include "platform_services.h"

#import <UIKit/UIKit.h>

namespace abp::ios {

double readFontScale()
{
    // The factor the system text size applies to a 100 pt body font (1.0 at the default size, up to ~3 at accessibility sizes).
    const CGFloat v = [[UIFontMetrics defaultMetrics] scaledValueForValue:100.0];
    return v > 0 ? double(v) / 100.0 : 1.0;
}

bool openAppInfo()
{
    NSURL *url = [NSURL URLWithString:UIApplicationOpenSettingsURLString];
    if (!url) return false;
    [[UIApplication sharedApplication] openURL:url options:@{} completionHandler:nil];
    return true;
}

void setKeepScreenOn(bool on)
{
    dispatch_async(dispatch_get_main_queue(), ^{ [UIApplication sharedApplication].idleTimerDisabled = on ? YES : NO; });
}

namespace {
UIBackgroundTaskIdentifier g_task = UIBackgroundTaskInvalid;
uint64_t g_generation = 0;
}

void endBackgroundGrace()
{
    if (g_task != UIBackgroundTaskInvalid) {
        [[UIApplication sharedApplication] endBackgroundTask:g_task];
        g_task = UIBackgroundTaskInvalid;
    }
    ++g_generation;
}

void beginBackgroundGrace(int seconds)
{
    if (g_task != UIBackgroundTaskInvalid) return;
    g_task = [[UIApplication sharedApplication] beginBackgroundTaskWithName:@"org.oriel.final-sync" expirationHandler:^{
        endBackgroundGrace();
    }];
    const uint64_t gen = ++g_generation;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, int64_t(seconds) * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
        if (g_generation == gen) endBackgroundGrace();
    });
}

} // namespace abp::ios
