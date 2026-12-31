// SPDX-License-Identifier: MIT
#include "android_cast_discovery.h"
#include <QCoreApplication>
#include <QJniEnvironment>
#include <QJniObject>
#include <QPointer>
#include <QtCore/qnativeinterface.h>
#include <jni.h>

namespace abp::cast {

namespace {
QPointer<AndroidCastDiscovery> g_self;

QString str(JNIEnv *env, jstring s)
{
    if (!s) return {};
    const jchar *c = env->GetStringChars(s, nullptr);
    const QString out(reinterpret_cast<const QChar *>(c), env->GetStringLength(s));
    env->ReleaseStringChars(s, c);
    return out;
}

void nFound(JNIEnv *env, jclass, jstring id, jstring name, jstring model, jstring host, jint port)
{
    CastDevice d;
    d.id = str(env, id); d.name = str(env, name); d.model = str(env, model); d.host = str(env, host);
    d.port = quint16(port);
    QPointer<AndroidCastDiscovery> self = g_self;
    if (!self || d.id.isEmpty() || d.host.isEmpty()) return;
    QMetaObject::invokeMethod(self, [self, d] { if (self) emit self->deviceFound(d); }, Qt::QueuedConnection);
}

void nLost(JNIEnv *env, jclass, jstring id)
{
    const QString i = str(env, id);
    QPointer<AndroidCastDiscovery> self = g_self;
    if (!self) return;
    QMetaObject::invokeMethod(self, [self, i] { if (self) emit self->deviceLost(i); }, Qt::QueuedConnection);
}

void nAvailability(JNIEnv *, jclass, jboolean ok)
{
    QPointer<AndroidCastDiscovery> self = g_self;
    if (!self) return;
    QMetaObject::invokeMethod(self, [self, ok] {
        if (!self) return;
        self->setAvailable(ok);
    }, Qt::QueuedConnection);
}
} // namespace

AndroidCastDiscovery::AndroidCastDiscovery(QObject *parent) : ICastDiscovery(parent)
{
    g_self = this;
    static const JNINativeMethod methods[] = {
        {"nativeFound", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;I)V", reinterpret_cast<void *>(nFound)},
        {"nativeLost", "(Ljava/lang/String;)V", reinterpret_cast<void *>(nLost)},
        {"nativeAvailability", "(Z)V", reinterpret_cast<void *>(nAvailability)}};
    QJniEnvironment env;
    if (!env.registerNativeMethods("org/oriel/core/CastDiscovery", methods, 3)) qWarning("cast: registering the CastDiscovery natives failed");
}

AndroidCastDiscovery::~AndroidCastDiscovery()
{
    stop();
    g_self = nullptr;
}

void AndroidCastDiscovery::setAvailable(bool ok)
{
    if (ok == m_available) return;
    m_available = ok;
    emit availabilityChanged();
}

void AndroidCastDiscovery::start()
{
    if (m_started) return;
    m_started = true;
    setAvailable(true);   // tried again on every start: the user may have granted the permission since
    const QJniObject ctx = QNativeInterface::QAndroidApplication::context();
    if (!ctx.isValid()) { setAvailable(false); return; }
    QJniObject::callStaticMethod<void>("org/oriel/core/CastDiscovery", "start", "(Landroid/content/Context;)V", ctx.object());
    QJniEnvironment().checkAndClearExceptions();
}

void AndroidCastDiscovery::stop()
{
    if (!m_started) return;
    m_started = false;
    QJniObject::callStaticMethod<void>("org/oriel/core/CastDiscovery", "stop", "()V");
    QJniEnvironment().checkAndClearExceptions();
}

} // namespace abp::cast
