// SPDX-License-Identifier: MIT
// `platform`: the few things the phone UI needs from the OS that Qt does not give QML. Published as a context property by
// main.cpp in both modes (in-process and `--remote`), so the UI process has it whichever process owns the core.
//   fontScale        the user's system font size factor (Android: Configuration.fontScale; elsewhere 1.0). Qt.application.font
//                    ignores it (A0 finding), so MobileWindow binds Theme.fontScale to this. Re-read when the app returns to the
//                    foreground, which is when a change in the system settings can have happened.
//   canOpenAppInfo / openAppInfo()
//                    Android: the system "App info" page of Oriel (ACTION_APPLICATION_DETAILS_SETTINGS), where the battery
//                    setting lives; elsewhere false and a no-op.
// The safe-area insets need nothing here: Qt 6.12 has the SafeArea attached type (QQuickSafeArea), which MobileWindow uses.
// The Android implementation (JNI) is src/app/android/platform_services_android.cpp.
#pragma once
#include <QObject>

namespace abp {

class PlatformServices : public QObject {
    Q_OBJECT
    Q_PROPERTY(double fontScale READ fontScale NOTIFY fontScaleChanged)
    Q_PROPERTY(bool canOpenAppInfo READ canOpenAppInfo CONSTANT)
public:
    explicit PlatformServices(QObject *parent = nullptr);
    double fontScale() const { return m_fontScale; }
    bool canOpenAppInfo() const;
    Q_INVOKABLE void openAppInfo();
    Q_INVOKABLE void refresh();            // re-read the system values (the app came back to the foreground)
    // Test hook: pretend the system reports this scale.
    void setFontScaleForTests(double s) { setFontScale(s); }
signals:
    void fontScaleChanged();
private:
    void setFontScale(double s);
    double m_fontScale = 1.0;
};

#ifdef Q_OS_ANDROID
namespace android {
double readFontScale();                    // Configuration.fontScale of the app resources; 1.0 when unknown
bool openAppInfo();                        // false when the activity could not be started
}
#endif

} // namespace abp
