// SPDX-License-Identifier: MIT
#include "token_store.h"
#ifndef ABP_NO_KEYCHAIN
#include "vault_store.h"
#include <QHash>
#include <QMutex>
#include <QPointer>
#include <QThread>
#include <qt6keychain/keychain.h>
#elif defined(Q_OS_IOS)
#include "platform/ios/apple_keychain.h"
#else
#include "platform/android/token_store_android.h"
#endif

namespace abp {

#ifndef ABP_NO_KEYCHAIN
// The QtKeychain end of the vault: raw one-item reads, writes and deletes. Jobs are children of the owning store.
class QtKeychainBackend : public QObject, public IKeychainBackend {
public:
    QtKeychainBackend() : m_owner(this) {}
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

// What the stores of one service share: the backend (QtKeychain unless a test supplies one) and the VaultStore on top of it.
// Members are destroyed in reverse order: the vault first, then the backend whose pending jobs (and so their callbacks) go with it.
struct VaultShared {
    std::unique_ptr<QtKeychainBackend> ownBackend;
    std::unique_ptr<VaultStore> vault;
};

namespace {
// One VaultShared per (service, thread, backend) while any KeychainTokenStore uses it. The registry holds weak references: the last
// store to go frees the cache and queue. Keyed by thread because a VaultStore and its keychain jobs are single-threaded objects.
QMutex g_registryLock;
QHash<QString, std::weak_ptr<VaultShared>> g_registry;

std::shared_ptr<VaultShared> sharedFor(const QString &service, IKeychainBackend *injected)
{
    const QString key = service + QLatin1Char('|') + QString::number(quintptr(QThread::currentThread()), 16) + QLatin1Char('|') +
                        QString::number(quintptr(injected), 16);
    QMutexLocker lock(&g_registryLock);
    for (auto it = g_registry.begin(); it != g_registry.end();)   // forget the ones nobody uses any more
        it = it.value().expired() ? g_registry.erase(it) : std::next(it);
    if (auto s = g_registry.value(key).lock()) return s;
    auto s = std::make_shared<VaultShared>();
    IKeychainBackend *backend = injected;
    if (!backend) {
        s->ownBackend = std::make_unique<QtKeychainBackend>();
        backend = s->ownBackend.get();
    }
    s->vault = std::make_unique<VaultStore>(backend, nullptr, service);
    g_registry.insert(key, s);
    return s;
}
}

// Desktop: every secret lives in ONE keychain item (see vault_store.h), so an updated, re-signed app asks for the password once.
KeychainTokenStore::KeychainTokenStore(QObject *parent, QString service) : QObject(parent), m_service(std::move(service))
{
    m_shared = sharedFor(m_service, nullptr);
}
KeychainTokenStore::KeychainTokenStore(QObject *parent, QString service, IKeychainBackend *backend) : QObject(parent), m_service(std::move(service))
{
    m_shared = sharedFor(m_service, backend);
}
KeychainTokenStore::~KeychainTokenStore() = default;

// A callback that arrives after this store (and so its owner) is gone is dropped, as it was when each store had its own jobs.
void KeychainTokenStore::read(const QString &a, std::function<void(const QString &, const QString &)> cb)
{
    QPointer<KeychainTokenStore> self(this);
    m_shared->vault->read(a, [self, cb](const QString &v, const QString &e) { if (self) cb(v, e); });
}
void KeychainTokenStore::write(const QString &a, const QString &t, std::function<void(const QString &)> cb)
{
    QPointer<KeychainTokenStore> self(this);
    m_shared->vault->write(a, t, [self, cb](const QString &e) { if (self) cb(e); });
}
void KeychainTokenStore::remove(const QString &a, std::function<void(const QString &)> cb)
{
    QPointer<KeychainTokenStore> self(this);
    m_shared->vault->remove(a, [self, cb](const QString &e) { if (self) cb(e); });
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
