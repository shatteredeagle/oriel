// SPDX-License-Identifier: MIT
#include "token_store.h"
#ifndef ABP_NO_KEYCHAIN
#include "vault_store.h"
#include <qt6keychain/keychain.h>
#elif defined(Q_OS_IOS)
#include "platform/ios/apple_keychain.h"
#else
#include "platform/android/token_store_android.h"
#endif

namespace abp {

#ifndef ABP_NO_KEYCHAIN
// The QtKeychain end of the vault: raw one-item reads, writes and deletes. Jobs are children of the owning store.
class QtKeychainBackend : public IKeychainBackend {
public:
    explicit QtKeychainBackend(QObject *owner) : m_owner(owner) {}
    void read(const QString &service, const QString &key, std::function<void(const QString &, bool, const QString &)> cb) override
    {
        auto *job = new QKeychain::ReadPasswordJob(service, m_owner);
        job->setKey(key);
        QObject::connect(job, &QKeychain::Job::finished, m_owner, [job, cb]() {
            if (job->error() == QKeychain::EntryNotFound)
                cb({}, false, {});
            else if (job->error() != QKeychain::NoError)   // locked or missing wallet, no Secret Service yet, access refused: an ERROR, never "no entry"
                cb({}, false, job->errorString().isEmpty() ? QStringLiteral("password store unavailable") : job->errorString());
            else
                cb(job->textData(), true, {});
            job->deleteLater();
        });
        job->start();
    }
    void write(const QString &service, const QString &key, const QString &value, std::function<void(const QString &)> cb) override
    {
        auto *job = new QKeychain::WritePasswordJob(service, m_owner);
        job->setKey(key);
        job->setTextData(value);
        QObject::connect(job, &QKeychain::Job::finished, m_owner, [job, cb]() {
            cb(job->error() == QKeychain::NoError ? QString() : (job->errorString().isEmpty() ? QStringLiteral("password store unavailable") : job->errorString()));
            job->deleteLater();
        });
        job->start();
    }
    void remove(const QString &service, const QString &key, std::function<void(const QString &)> cb) override
    {
        auto *job = new QKeychain::DeletePasswordJob(service, m_owner);
        job->setKey(key);
        QObject::connect(job, &QKeychain::Job::finished, m_owner, [job, cb]() {
            cb(job->error() == QKeychain::NoError || job->error() == QKeychain::EntryNotFound ? QString() : job->errorString());
            job->deleteLater();
        });
        job->start();
    }
private:
    QObject *m_owner;
};

// Desktop: every secret lives in ONE keychain item (see vault_store.h), so an updated, re-signed app asks for the password once.
KeychainTokenStore::KeychainTokenStore(QObject *parent, QString service) : QObject(parent), m_service(std::move(service))
{
    m_backend = new QtKeychainBackend(this);
    m_vault = new VaultStore(m_backend, this, m_service);
}
KeychainTokenStore::~KeychainTokenStore() { delete m_backend; }
void KeychainTokenStore::read(const QString &a, std::function<void(const QString &, const QString &)> cb) { m_vault->read(a, std::move(cb)); }
void KeychainTokenStore::write(const QString &a, const QString &t, std::function<void(const QString &)> cb) { m_vault->write(a, t, std::move(cb)); }
void KeychainTokenStore::remove(const QString &a, std::function<void(const QString &)> cb) { m_vault->remove(a, std::move(cb)); }

#else
// Android and iOS: no QtKeychain. KeychainTokenStore forwards to the Keystore-backed store (docs/mobile/android-design.md
// section 7), so every default-constructed Session and reader in either process uses it.
KeychainTokenStore::KeychainTokenStore(QObject *parent, QString service) : QObject(parent), m_service(std::move(service)) {}
ITokenStore *KeychainTokenStore::impl()
{
#ifdef Q_OS_IOS
    if (!m_impl) m_impl = ios::createAppleTokenStore(this);   // Keychain, after-first-unlock, this device only
#else
    if (!m_impl) m_impl = android::createAndroidTokenStore(this);
#endif
    return m_impl;
}
void KeychainTokenStore::read(const QString &a, std::function<void(const QString &, const QString &)> cb) { impl()->read(a, std::move(cb)); }
void KeychainTokenStore::write(const QString &a, const QString &t, std::function<void(const QString &)> cb) { impl()->write(a, t, std::move(cb)); }
void KeychainTokenStore::remove(const QString &a, std::function<void(const QString &)> cb) { impl()->remove(a, std::move(cb)); }
#endif

} // namespace abp
