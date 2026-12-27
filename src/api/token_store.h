// SPDX-License-Identifier: MIT
// Where the auth token lives. Production: OS keychain via QtKeychain. Never plain text on disk.
#pragma once
#include <QObject>
#include <functional>
#include <memory>

namespace abp {

class VaultStore;
class IKeychainBackend;
struct VaultShared;

class ITokenStore {
public:
    virtual ~ITokenStore() = default;
    // Callbacks run on the caller's thread. Three outcomes of read(): present (token set, error empty), absent (token empty, error empty),
// error (error set; the token is empty and means NOTHING: the store could not be read, so the entry may well exist and callers must
// neither sign out nor delete anything because of it, but retry).
    virtual void read(const QString &account, std::function<void(const QString &token, const QString &error)> cb) = 0;
    virtual void write(const QString &account, const QString &token, std::function<void(const QString &error)> cb) = 0;
    virtual void remove(const QString &account, std::function<void(const QString &error)> cb) = 0;
};

class KeychainTokenStore : public QObject, public ITokenStore {
    Q_OBJECT
public:
    explicit KeychainTokenStore(QObject *parent = nullptr, QString service = QStringLiteral("oriel"));
#ifndef ABP_NO_KEYCHAIN
    // Test seam: use `backend` (borrowed, must outlive every store using it) instead of QtKeychain.
    KeychainTokenStore(QObject *parent, QString service, IKeychainBackend *backend);
    ~KeychainTokenStore() override;
#endif
    void read(const QString &account, std::function<void(const QString &, const QString &)> cb) override;
    void write(const QString &account, const QString &token, std::function<void(const QString &)> cb) override;
    void remove(const QString &account, std::function<void(const QString &)> cb) override;
private:
    QString m_service;
#ifndef ABP_NO_KEYCHAIN
    // Desktop: all secrets in one keychain item (vault_store.h). Every store of the same service on the same thread shares ONE
    // VaultStore (one cache, one queue), so two stores cannot overwrite each other's newer values with a stale blob.
    std::shared_ptr<VaultShared> m_shared;
#else
    ITokenStore *impl();                 // Android: the Keystore-backed store, created on first use
    ITokenStore *m_impl = nullptr;
#endif
};

} // namespace abp
