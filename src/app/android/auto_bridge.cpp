// SPDX-License-Identifier: MIT
#include <QtGlobal>
#include "auto_bridge.h"

#ifdef Q_OS_ANDROID
#include "app/android/core_host.h"
#include <QCoreApplication>
#include <QJniEnvironment>
#include <QMetaObject>
#include <QVariantMap>
#include <jni.h>

namespace abp::android {
namespace {

QString toQString(JNIEnv *env, jstring s)
{
    if (!s) return {};
    const jchar *c = env->GetStringChars(s, nullptr);
    const QString out = QString(reinterpret_cast<const QChar *>(c), env->GetStringLength(s));
    env->ReleaseStringChars(s, c);
    return out;
}

jstring toJString(JNIEnv *env, const QString &s)
{
    return env->NewString(reinterpret_cast<const jchar *>(s.constData()), jsize(s.size()));
}

jobjectArray nSearch(JNIEnv *env, jclass, jstring jq, jint limit)
{
    OrielCore *c = core();
    if (!c) return nullptr;
    const QString query = toQString(env, jq);
    QVariantList hits;
    bool ready = false;
    // The catalog belongs to the core's thread: run there and wait (a few ms for a library of thousands).
    QMetaObject::invokeMethod(c, [&] {
        ready = c->library()->totalCount() > 0;
        // "format:audio": an ebook-only entry can never be played in the car.
        if (ready) hits = c->catalog()->search(query + QStringLiteral(" format:audio"), int(limit));
    }, Qt::BlockingQueuedConnection);
    if (!ready) return nullptr;
    jclass str = env->FindClass("java/lang/String");
    jobjectArray arr = env->NewObjectArray(jsize(hits.size() * 5), str, nullptr);
    jsize i = 0;
    for (const QVariant &v : hits) {
        const QVariantMap m = v.toMap();
        const QString vals[5] = {m.value("bookId").toString(), m.value("title").toString(), m.value("author").toString(),
                                 m.value("field").toString(), QString::number(m.value("score").toInt())};
        for (const QString &s : vals) {
            jstring js = toJString(env, s);
            env->SetObjectArrayElement(arr, i++, js);
            env->DeleteLocalRef(js);
        }
    }
    env->DeleteLocalRef(str);
    return arr;
}

jboolean nLoadBook(JNIEnv *env, jclass, jstring jid, jboolean play)
{
    OrielCore *c = core();
    if (!c) return JNI_FALSE;
    const QString id = toQString(env, jid);
    const bool p = play == JNI_TRUE;
    QMetaObject::invokeMethod(c, [id, p] { loadBook(id, p); }, Qt::QueuedConnection);
    return JNI_TRUE;
}

// A car connected (CarState, :core process): pull the other devices' positions now, so "press play" resumes where the laptop stopped.
void nCarConnected(JNIEnv *, jclass)
{
    OrielCore *c = core();
    if (!c) return;
    QMetaObject::invokeMethod(c, [c] { c->noteCarConnected(); }, Qt::QueuedConnection);
}

} // namespace

void registerAutoBridge()
{
    static const JNINativeMethod methods[] = {
        {"nativeSearch", "(Ljava/lang/String;I)[Ljava/lang/String;", reinterpret_cast<void *>(nSearch)},
        {"nativeLoadBook", "(Ljava/lang/String;Z)Z", reinterpret_cast<void *>(nLoadBook)},
        {"nativeCarConnected", "()V", reinterpret_cast<void *>(nCarConnected)},
    };
    QJniEnvironment env;
    if (!env.registerNativeMethods("org/oriel/auto/CoreBridge", methods, int(sizeof(methods) / sizeof(methods[0]))))
        qWarning("android auto: registering the CoreBridge natives failed");
}

} // namespace abp::android
#else
namespace abp::android {
void registerAutoBridge() {}
}
#endif
