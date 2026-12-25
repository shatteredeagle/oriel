// SPDX-License-Identifier: MIT
#include "jni_bridge.h"

#include <QCoreApplication>
#include <QJniEnvironment>
#include <QJniObject>
#include <QtCore/qnativeinterface.h>
#include <QDebug>
#include <atomic>
#include <jni.h>

namespace abp::android::detail {

static std::atomic<Relay *> g_relay{nullptr};

static QString toQString(JNIEnv *env, jstring s)
{
    if (!s) return {};
    const jchar *c = env->GetStringChars(s, nullptr);
    const QString out = QString(reinterpret_cast<const QChar *>(c), env->GetStringLength(s));
    env->ReleaseStringChars(s, c);
    return out;
}

// Reports ExoPlayer sent before it processed the newest setSource carry an older generation: they describe the previous
// track and must not be applied to the new one (R3P-21).
static std::atomic<int> g_sourceGen{0};
void setSourceGeneration(int gen) { g_sourceGen.store(gen); }

static void nPosition(JNIEnv *, jclass, jlong ms, jint gen)
{
    if (gen != g_sourceGen.load()) return;
    if (Relay *r = g_relay.load()) emit r->position(qint64(ms));
}
static void nFinished(JNIEnv *, jclass, jint gen)
{
    if (gen != g_sourceGen.load()) return;
    if (Relay *r = g_relay.load()) emit r->finished();
}
static void nBuffering(JNIEnv *, jclass, jboolean b)
{
    if (Relay *r = g_relay.load()) emit r->buffering(b == JNI_TRUE);
}
static void nError(JNIEnv *env, jclass, jstring m)
{
    const QString msg = toQString(env, m);
    if (Relay *r = g_relay.load()) emit r->error(msg);
}
static void nSystemPause(JNIEnv *, jclass, jint reason)
{
    if (Relay *r = g_relay.load()) emit r->systemPause(int(reason));
}
static void nCommand(JNIEnv *, jclass, jint cmd, jdouble arg)
{
    if (Relay *r = g_relay.load()) emit r->command(int(cmd), double(arg));
}

// Diagnostics round trip: answered from the Relay's own (the core's Qt) thread, so a blocked event loop shows as no answer.
static void nPing(JNIEnv *, jclass, jlong seq)
{
    if (Relay *r = g_relay.load())
        QMetaObject::invokeMethod(r, [seq] {
            QJniObject::callStaticMethod<void>("org/oriel/NativeBridge", "pong", "(J)V", jlong(seq));
        }, Qt::QueuedConnection);
}

Relay *relay()
{
    if (Relay *r = g_relay.load()) return r;
    auto *r = new Relay;   // lives for the process; its thread is the thread of the first caller (the core)
    r->moveToThread(QCoreApplication::instance() ? QCoreApplication::instance()->thread() : r->thread());
    g_relay.store(r);

    static const JNINativeMethod methods[] = {
        {"nativePosition", "(JI)V", reinterpret_cast<void *>(nPosition)},
        {"nativeFinished", "(I)V", reinterpret_cast<void *>(nFinished)},
        {"nativeBuffering", "(Z)V", reinterpret_cast<void *>(nBuffering)},
        {"nativeError", "(Ljava/lang/String;)V", reinterpret_cast<void *>(nError)},
        {"nativeSystemPause", "(I)V", reinterpret_cast<void *>(nSystemPause)},
        {"nativeCommand", "(ID)V", reinterpret_cast<void *>(nCommand)},
        {"nativePing", "(J)V", reinterpret_cast<void *>(nPing)},
    };
    QJniEnvironment env;
    if (!env.registerNativeMethods("org/oriel/NativeBridge", methods, int(sizeof(methods) / sizeof(methods[0]))))
        qWarning("android audio: registering the NativeBridge natives failed");
    attachContext();
    QJniObject::callStaticMethod<void>("org/oriel/NativeBridge", "markReady", "()V");
    return r;
}

void replayPendingPlay()
{
    QJniObject::callStaticMethod<void>("org/oriel/NativeBridge", "replayPendingPlay", "()V");
}

void attachContext()
{
    const QJniObject ctx = QNativeInterface::QAndroidApplication::context();
    if (!ctx.isValid()) {
        qWarning("android audio: no Android context to attach");
        return;
    }
    QJniObject::callStaticMethod<void>("org/oriel/PlayerBridge", "attach", "(Landroid/content/Context;)V", ctx.object<jobject>());
}

} // namespace abp::android::detail
