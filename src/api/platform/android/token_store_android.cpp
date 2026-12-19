// SPDX-License-Identifier: MIT
#include "token_store_android.h"
#ifdef Q_OS_ANDROID
#include <QCoreApplication>
#include <QJniEnvironment>
#include <QJniObject>
#endif

namespace abp {

VaultTokenStore::VaultTokenStore(std::unique_ptr<IVault> vault, QObject *parent) : QObject(parent), m_vault(std::move(vault)) {}

void VaultTokenStore::read(const QString &account, std::function<void(const QString &, const QString &)> cb)
{
    QString token, err;
    if (!m_vault->get(account, &token, &err)) {
        cb({}, err.isEmpty() ? QStringLiteral("token vault failure") : err);
        return;
    }
    cb(token, {});   // missing, or undecryptable (treated as signed out): empty token, empty error
}

void VaultTokenStore::write(const QString &account, const QString &token, std::function<void(const QString &)> cb)
{
    QString err;
    if (!m_vault->put(account, token, &err))
        cb(err.isEmpty() ? QStringLiteral("token vault failure") : err);
    else
        cb({});
}

void VaultTokenStore::remove(const QString &account, std::function<void(const QString &)> cb)
{
    QString err;
    if (!m_vault->del(account, &err))
        cb(err.isEmpty() ? QStringLiteral("token vault failure") : err);
    else
        cb({});
}

#ifdef Q_OS_ANDROID
namespace {

// org.oriel.core.TokenVault: static methods that never throw.
//   String read(Context, String account)            token, or null when missing/undecryptable
//   String write(Context, String account, String t) "" on success, else an error message (no secret in it)
//   String remove(Context, String account)          "" on success, else an error message
constexpr const char *kClass = "org/oriel/core/TokenVault";
bool jniFailed() { QJniEnvironment env; return env.checkAndClearExceptions(); }

class JniVault : public IVault {
public:
    bool get(const QString &account, QString *token, QString *error) override
    {
        if (!ready(error)) return false;
        QJniObject r = QJniObject::callStaticObjectMethod(kClass, "read",
            "(Landroid/content/Context;Ljava/lang/String;)Ljava/lang/String;", ctx().object(),
            QJniObject::fromString(account).object<jstring>());
        if (jniFailed()) { *error = QStringLiteral("token vault JNI error"); return false; }
        *token = r.isValid() ? r.toString() : QString();
        return true;
    }
    bool put(const QString &account, const QString &token, QString *error) override
    {
        if (!ready(error)) return false;
        QJniObject r = QJniObject::callStaticObjectMethod(kClass, "write",
            "(Landroid/content/Context;Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;", ctx().object(),
            QJniObject::fromString(account).object<jstring>(), QJniObject::fromString(token).object<jstring>());
        return finish(r, error);
    }
    bool del(const QString &account, QString *error) override
    {
        if (!ready(error)) return false;
        QJniObject r = QJniObject::callStaticObjectMethod(kClass, "remove",
            "(Landroid/content/Context;Ljava/lang/String;)Ljava/lang/String;", ctx().object(),
            QJniObject::fromString(account).object<jstring>());
        return finish(r, error);
    }
private:
    static QJniObject ctx() { return QJniObject(QNativeInterface::QAndroidApplication::context()); }
    static bool ready(QString *error)
    {
        if (!ctx().isValid()) { *error = QStringLiteral("no Android context"); return false; }
        return true;
    }
    static bool finish(const QJniObject &r, QString *error)
    {
        if (jniFailed()) { *error = QStringLiteral("token vault JNI error"); return false; }
        const QString s = r.isValid() ? r.toString() : QStringLiteral("token vault returned null");
        if (!s.isEmpty()) { *error = s; return false; }
        return true;
    }
};

} // namespace

namespace android {
ITokenStore *createAndroidTokenStore(QObject *parent)
{
    return new VaultTokenStore(std::make_unique<JniVault>(), parent);
}
} // namespace android
#endif

} // namespace abp
