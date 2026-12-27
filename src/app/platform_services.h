// SPDX-License-Identifier: MIT
// `platform`: the few things the phone UI needs from the OS that Qt does not give QML. Published as a context property by
// main.cpp in both modes (in-process and `--remote`), so the UI process has it whichever process owns the core.
//   fontScale        the user's system font size factor (Android: Configuration.fontScale; elsewhere 1.0). Qt.application.font
//                    ignores it (A0 finding), so MobileWindow binds Theme.fontScale to this. Re-read when the app returns to the
//                    foreground, which is when a change in the system settings can have happened.
//   canOpenAppInfo / openAppInfo()
//                    Android: the system "App info" page of Oriel (ACTION_APPLICATION_DETAILS_SETTINGS), where the battery
//                    setting lives; elsewhere false and a no-op.
//   canShareLog / shareLog()
//                    Android: hands the persistent diagnostics log (org.oriel.OrielLog, 7 days) to the share sheet; Settings, About.
//   setKeepScreenOn(bool) / keepScreenOn
//                    Android: FLAG_KEEP_SCREEN_ON on the activity window, set on the UI thread. The phone reader asks for it
//                    while Read Along follows the audio or text-to-speech is running, and drops it when that stops or the
//                    reader closes. Elsewhere it only remembers the value (desktop no-op).
// The safe-area insets need nothing here: Qt 6.12 has the SafeArea attached type (QQuickSafeArea), which MobileWindow uses.
// The Android implementation (JNI) is src/app/android/platform_services_android.cpp.
#pragma once
#include <QObject>

namespace abp {

class PlatformServices : public QObject {
    Q_OBJECT
    Q_PROPERTY(double fontScale READ fontScale NOTIFY fontScaleChanged)
    Q_PROPERTY(bool canOpenAppInfo READ canOpenAppInfo CONSTANT)
    Q_PROPERTY(bool canShareLog READ canShareLog CONSTANT)   // Android: the persistent diagnostics log can be shared
    Q_PROPERTY(bool canShareText READ canShareText CONSTANT)   // Android: a short text (the pairing code) can go to the share sheet
    Q_PROPERTY(bool keepScreenOn READ keepScreenOn NOTIFY keepScreenOnChanged)
public:
    explicit PlatformServices(QObject *parent = nullptr);
    double fontScale() const { return m_fontScale; }
    bool canOpenAppInfo() const;
    bool canShareLog() const;
    Q_INVOKABLE void openAppInfo();
    bool canShareText() const;
    Q_INVOKABLE void shareText(const QString &text, const QString &title);   // Android: the system share sheet with this text
    Q_INVOKABLE void announce(const QString &text);   // Android: TalkBack reads this aloud (a state change the user did not touch); elsewhere nothing
    Q_INVOKABLE void shareLog();           // Android: the system share sheet with the last days of filesDir/logs as one text file
    bool keepScreenOn() const { return m_keepOn; }
    Q_INVOKABLE void setKeepScreenOn(bool on);
    Q_INVOKABLE bool needsNotificationPermission() const;   // Android 13+: not granted and not yet answered (the UI explains, then asks)
    Q_INVOKABLE void answerNotificationPrompt(bool allow);  // allow: show the system dialog; either way the prompt is not shown again
    Q_INVOKABLE bool notificationsEnabled() const;          // Android: this app may post notifications right now (false elsewhere)
    Q_INVOKABLE bool openNotificationSettings();            // Android: the system notification settings of this app
    Q_INVOKABLE void refresh();            // re-read the system values (the app came back to the foreground)
    // Test hook: pretend the system reports this scale.
    void setFontScaleForTests(double s) { setFontScale(s); }
signals:
    void fontScaleChanged();
    void keepScreenOnChanged();
private:
    void setFontScale(double s);
    double m_fontScale = 1.0;
    bool m_keepOn = false;
};

#ifdef Q_OS_IOS
namespace ios {   // src/app/ios/platform_services_ios.mm
double readFontScale();                    // UIFontMetrics: the Dynamic Type factor of the system text size; 1.0 when unknown
bool openAppInfo();                        // Settings, Oriel (UIApplicationOpenSettingsURLString)
void setKeepScreenOn(bool on);             // UIApplication.idleTimerDisabled
// Marks the end of the user's session in the foreground: a short UIApplication background task so the last sync/close request
// finishes after the app was left (suspension can follow at once). Ends by itself after `seconds`, or when ended explicitly.
void beginBackgroundGrace(int seconds);
void endBackgroundGrace();
}
#endif

#ifdef Q_OS_ANDROID
namespace android {
double readFontScale();                    // Configuration.fontScale of the app resources; 1.0 when unknown
bool shareLog();                           // false when nothing could be shared
bool shareText(const QString &text, const QString &title);   // org.oriel.TextOut: ACTION_SEND text/plain through the chooser
void announce(const QString &text);        // org.oriel.TextOut: View.announceForAccessibility on the UI thread
bool openAppInfo();                        // false when the activity could not be started
bool needsNotificationPermission();        // org.oriel.UiLauncher: SDK 33+, POST_NOTIFICATIONS not granted, prompt not answered yet
bool notificationsEnabled();               // org.oriel.UiLauncher: NotificationManager.areNotificationsEnabled()
bool openNotificationSettings();           // org.oriel.UiLauncher: ACTION_APP_NOTIFICATION_SETTINGS
void answerNotificationPrompt(bool allow); // org.oriel.UiLauncher: remembers the answer; on allow, the system permission dialog
void setKeepScreenOn(bool on);             // FLAG_KEEP_SCREEN_ON on the activity window (posted to the Android UI thread)
}
#endif

} // namespace abp
