// SPDX-License-Identifier: MIT
// PlatformServices on Android (JNI). Compiled for Android only (src/app/CMakeLists.txt). Needs no permission.
#include "../platform_services.h"
#include <QCoreApplication>
#include <QJniEnvironment>
#include <QJniObject>

namespace abp::android {

namespace {
QJniObject appContext() { return QNativeInterface::QAndroidApplication::context(); }
bool clearException()
{
    QJniEnvironment env;
    if (!env->ExceptionCheck()) return false;
    env->ExceptionClear();
    return true;
}
}

double readFontScale()
{
    const QJniObject ctx = appContext();
    if (!ctx.isValid()) return 1.0;
    const QJniObject res = ctx.callObjectMethod("getResources", "()Landroid/content/res/Resources;");
    if (!res.isValid()) return 1.0;
    const QJniObject cfg = res.callObjectMethod("getConfiguration", "()Landroid/content/res/Configuration;");
    if (!cfg.isValid()) return 1.0;
    const double s = double(cfg.getField<jfloat>("fontScale"));
    return clearException() ? 1.0 : s;
}

// Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS, Uri.fromParts("package", packageName, null)), started as a new task so it
// also works from the service context.
bool openAppInfo()
{
    const QJniObject ctx = appContext();
    if (!ctx.isValid()) return false;
    const QJniObject action = QJniObject::fromString(QStringLiteral("android.settings.APPLICATION_DETAILS_SETTINGS"));
    QJniObject intent("android/content/Intent", "(Ljava/lang/String;)V", action.object<jstring>());
    const QJniObject scheme = QJniObject::fromString(QStringLiteral("package"));
    const QJniObject pkg = ctx.callObjectMethod("getPackageName", "()Ljava/lang/String;");
    const QJniObject uri = QJniObject::callStaticObjectMethod("android/net/Uri", "fromParts",
        "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)Landroid/net/Uri;", scheme.object<jstring>(), pkg.object<jstring>(), nullptr);
    if (!uri.isValid() || clearException()) return false;
    intent.callObjectMethod("setData", "(Landroid/net/Uri;)Landroid/content/Intent;", uri.object());
    intent.callObjectMethod("addFlags", "(I)Landroid/content/Intent;", jint(0x10000000));   // FLAG_ACTIVITY_NEW_TASK
    ctx.callMethod<void>("startActivity", "(Landroid/content/Intent;)V", intent.object());
    return !clearException();
}

bool needsNotificationPermission()
{
    const QJniObject ctx = appContext();
    if (!ctx.isValid()) return false;
    const jboolean r = QJniObject::callStaticMethod<jboolean>("org/oriel/UiLauncher", "needsNotificationPermission", "(Landroid/content/Context;)Z", ctx.object());
    return !clearException() && r;
}

bool notificationsEnabled()
{
    const QJniObject ctx = appContext();
    if (!ctx.isValid()) return false;
    const jboolean r = QJniObject::callStaticMethod<jboolean>("org/oriel/UiLauncher", "notificationsEnabled", "(Landroid/content/Context;)Z", ctx.object());
    return !clearException() && r;
}

bool openNotificationSettings()
{
    const QJniObject ctx = appContext();
    if (!ctx.isValid()) return false;
    const jboolean r = QJniObject::callStaticMethod<jboolean>("org/oriel/UiLauncher", "openNotificationSettings", "(Landroid/content/Context;)Z", ctx.object());
    return !clearException() && r;
}

void answerNotificationPrompt(bool allow)
{
    const QJniObject ctx = appContext();
    if (!ctx.isValid()) return;
    QJniObject::callStaticMethod<void>("org/oriel/UiLauncher", "answerNotificationPrompt", "(Landroid/content/Context;Z)V", ctx.object(), jboolean(allow));
    clearException();
}

bool shareLog()
{
    const QJniObject ctx = appContext();
    if (!ctx.isValid()) return false;
    const jboolean ok = QJniObject::callStaticMethod<jboolean>("org/oriel/LogShare", "share", "(Landroid/content/Context;)Z", ctx.object());
    return !clearException() && ok;
}

bool shareText(const QString &text, const QString &title)
{
    const QJniObject ctx = appContext();
    if (!ctx.isValid()) return false;
    const jboolean ok = QJniObject::callStaticMethod<jboolean>("org/oriel/TextOut", "shareText", "(Landroid/content/Context;Ljava/lang/String;Ljava/lang/String;)Z",
                                                               ctx.object(), QJniObject::fromString(text).object<jstring>(), QJniObject::fromString(title).object<jstring>());
    return !clearException() && ok;
}

// TalkBack reads the text; View.announceForAccessibility must be called on the Android UI thread.
void announce(const QString &text)
{
    QNativeInterface::QAndroidApplication::runOnAndroidMainThread([text]() {
        const QJniObject activity = QNativeInterface::QAndroidApplication::context();
        if (!activity.isValid()) return;
        QJniObject::callStaticMethod<void>("org/oriel/TextOut", "announce", "(Landroid/content/Context;Ljava/lang/String;)V", activity.object(),
                                           QJniObject::fromString(text).object<jstring>());
        clearException();
    });
}

// Activity.getWindow().addFlags / clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON = 0x80), on the Android UI thread.
void setKeepScreenOn(bool on)
{
    QNativeInterface::QAndroidApplication::runOnAndroidMainThread([on]() {
        const QJniObject activity = QNativeInterface::QAndroidApplication::context();
        if (!activity.isValid()) return;
        const QJniObject window = activity.callObjectMethod("getWindow", "()Landroid/view/Window;");
        if (!window.isValid() || clearException()) return;
        window.callMethod<void>(on ? "addFlags" : "clearFlags", "(I)V", jint(0x80));
        clearException();
    });
}

} // namespace abp::android
