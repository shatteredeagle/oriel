// SPDX-License-Identifier: MIT
#include "token_store.h"
#ifndef ABP_NO_KEYCHAIN
#include <qt6keychain/keychain.h>
#elif defined(Q_OS_IOS)
#include "platform/ios/apple_keychain.h"
#else
#include "platform/android/token_store_android.h"
#endif

namespace abp {

#ifndef ABP_NO_KEYCHAIN
KeychainTokenStore::KeychainTokenStore(QObject *parent, QString service) : QObject(parent), m_service(std::move(service)) {}

void KeychainTokenStore::read(const QString &account, std::function<void(const QString &, const QString &)> cb)
{
    auto *job = new QKeychain::ReadPasswordJob(m_service, this);
    job->setKey(account);
    connect(job, &QKeychain::Job::finished, this, [job, cb]() {
        if (job->error() == QKeychain::EntryNotFound)
            cb({}, {});
        else if (job->error() != QKeychain::NoError)   // locked or missing wallet, no Secret Service yet, access refused: an ERROR, never "no entry"
            cb({}, job->errorString().isEmpty() ? QStringLiteral("password store unavailable") : job->errorString());
        else
            cb(job->textData(), {});
        job->deleteLater();
    });
    job->start();
}

void KeychainTokenStore::write(const QString &account, const QString &token, std::function<void(const QString &)> cb)
{
    auto *job = new QKeychain::WritePasswordJob(m_service, this);
    job->setKey(account);
    job->setTextData(token);
    connect(job, &QKeychain::Job::finished, this, [job, cb]() {
        cb(job->error() == QKeychain::NoError ? QString() : job->errorString());
        job->deleteLater();
    });
    job->start();
}

void KeychainTokenStore::remove(const QString &account, std::function<void(const QString &)> cb)
{
    auto *job = new QKeychain::DeletePasswordJob(m_service, this);
    job->setKey(account);
    connect(job, &QKeychain::Job::finished, this, [job, cb]() {
        cb(job->error() == QKeychain::NoError || job->error() == QKeychain::EntryNotFound ? QString() : job->errorString());
        job->deleteLater();
    });
    job->start();
}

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
