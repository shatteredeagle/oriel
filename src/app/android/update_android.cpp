// SPDX-License-Identifier: MIT
// The Android side of UpdateChecker (JNI to org.oriel.UpdateInstall). Compiled for Android only (src/app/CMakeLists.txt).
// Runs in the UI process: the installer intent is started with the Activity context.
#include "../update_checker.h"
#include <QCoreApplication>
#include <QJniEnvironment>
#include <QJniObject>

namespace abp::update::android {

namespace {
bool clearException()
{
    QJniEnvironment env;
    if (!env->ExceptionCheck()) return false;
    env->ExceptionClear();
    return true;
}
}

bool isPlayInstall()
{
    const QJniObject ctx = QNativeInterface::QAndroidApplication::context();
    if (!ctx.isValid()) return false;
    const jboolean r = QJniObject::callStaticMethod<jboolean>("org/oriel/UpdateInstall", "isPlayInstall", "(Landroid/content/Context;)Z", ctx.object());
    return !clearException() && r;
}

int installApk(const QString &path)
{
    const QJniObject ctx = QNativeInterface::QAndroidApplication::context();
    if (!ctx.isValid()) return 2;
    const QJniObject p = QJniObject::fromString(path);
    const jint r = QJniObject::callStaticMethod<jint>("org/oriel/UpdateInstall", "install", "(Landroid/content/Context;Ljava/lang/String;)I", ctx.object(), p.object<jstring>());
    return clearException() ? 2 : int(r);
}

} // namespace abp::update::android
