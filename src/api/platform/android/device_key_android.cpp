// SPDX-License-Identifier: MIT
#include "device_key_android.h"
#ifdef Q_OS_ANDROID
#include <QJniEnvironment>
#include <QJniObject>
#endif

namespace abp {

#ifdef Q_OS_ANDROID
namespace {
constexpr const char *kClass = "org/oriel/core/DeviceKey";
const QString kAlias = QStringLiteral("oriel-gateway-device");

QByteArray toBytes(const QJniObject &arr)
{
    if (!arr.isValid()) return {};
    QJniEnvironment env;
    auto a = arr.object<jbyteArray>();
    const jsize n = env->GetArrayLength(a);
    QByteArray out(int(n), 0);
    env->GetByteArrayRegion(a, 0, n, reinterpret_cast<jbyte *>(out.data()));
    return out;
}
bool jniFailed() { QJniEnvironment env; return env.checkAndClearExceptions(); }
}
#endif

std::unique_ptr<IKeyStore> AndroidKeystoreKeyStore::create()
{
#ifdef Q_OS_ANDROID
    const jboolean ok = QJniObject::callStaticMethod<jboolean>(kClass, "available", "()Z");
    if (jniFailed() || !ok) return nullptr;
    return std::unique_ptr<IKeyStore>(new AndroidKeystoreKeyStore);
#else
    return nullptr;
#endif
}

void AndroidKeystoreKeyStore::load(std::function<void(bool)> done)
{
#ifdef Q_OS_ANDROID
    m_pub.clear();
    QJniObject r = QJniObject::callStaticObjectMethod(kClass, "publicKey", "(Ljava/lang/String;)[B", QJniObject::fromString(kAlias).object<jstring>());
    if (!jniFailed()) {
        const QByteArray b = toBytes(r);
        if (b.size() == 64) m_pub = b;
    }
#endif
    done(exists());
}

void AndroidKeystoreKeyStore::generate(std::function<void(const QString &)> done)
{
#ifdef Q_OS_ANDROID
    QJniObject r = QJniObject::callStaticObjectMethod(kClass, "generate", "(Ljava/lang/String;)Ljava/lang/String;", QJniObject::fromString(kAlias).object<jstring>());
    if (jniFailed()) { done(QStringLiteral("device key JNI error")); return; }
    const QString err = r.isValid() ? r.toString() : QStringLiteral("device key: no answer");
    if (!err.isEmpty()) { done(err); return; }
    load([done](bool ok) { done(ok ? QString() : QStringLiteral("device key not readable after generation")); });
#else
    done(QStringLiteral("Android Keystore not available"));
#endif
}

QByteArray AndroidKeystoreKeyStore::sign(const QByteArray &message, QString *error) const
{
#ifdef Q_OS_ANDROID
    QJniEnvironment env;
    jbyteArray in = env->NewByteArray(message.size());
    env->SetByteArrayRegion(in, 0, message.size(), reinterpret_cast<const jbyte *>(message.constData()));
    QJniObject r = QJniObject::callStaticObjectMethod(kClass, "sign", "(Ljava/lang/String;[B)[B", QJniObject::fromString(kAlias).object<jstring>(), in);
    env->DeleteLocalRef(in);
    const QByteArray sig = jniFailed() ? QByteArray() : toBytes(r);
    if (sig.size() != 64) { if (error) *error = QStringLiteral("the Keystore refused to sign"); return {}; }
    return sig;
#else
    Q_UNUSED(message);
    if (error) *error = QStringLiteral("Android Keystore not available");
    return {};
#endif
}

void AndroidKeystoreKeyStore::remove(std::function<void(const QString &)> done)
{
    m_pub.clear();
#ifdef Q_OS_ANDROID
    QJniObject r = QJniObject::callStaticObjectMethod(kClass, "remove", "(Ljava/lang/String;)Ljava/lang/String;", QJniObject::fromString(kAlias).object<jstring>());
    done(jniFailed() ? QStringLiteral("device key JNI error") : (r.isValid() ? r.toString() : QString()));
#else
    done({});
#endif
}

} // namespace abp
