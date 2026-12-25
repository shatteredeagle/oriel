// SPDX-License-Identifier: MIT
// iOS secrets (docs/ios/PLAN.md sections 5 and 6): the auth token in the Keychain and the gateway device key in the Secure
// Enclave. Objective-C++ in apple_keychain.mm; the header is plain C++.
//
//   createAppleTokenStore(parent)      ITokenStore over a Keychain-backed IVault (the token logic is VaultTokenStore, shared with
//                                      Android). Items are generic passwords, service "oriel", accessible after the first unlock
//                                      on this device only: sync runs with the phone locked, and the token must not travel
//                                      through backups or to another device.
//   SecureEnclaveKeyStore::create()    P-256 key made inside the Secure Enclave (not exportable). null on the simulator and where
//                                      the chip has no Enclave; the caller then uses SoftwareKeyStore (the key bytes in the Keychain).
#pragma once
#include "../../device_identity.h"
#include "../android/token_store_android.h"   // IVault + VaultTokenStore (plain Qt, shared with Android)

namespace abp {

namespace ios {
// Never returns null. Owned by `parent`.
ITokenStore *createAppleTokenStore(QObject *parent);
// The blocking Keychain vault itself, for tests that run on macOS with a throwaway service name.
std::unique_ptr<IVault> createKeychainVault(const QString &service);
}

class SecureEnclaveKeyStore : public IKeyStore {
public:
    static std::unique_ptr<IKeyStore> create();
    QString kind() const override { return QStringLiteral("secure-enclave"); }
    void load(std::function<void(KeyLoad, const QString &)> done) override;
    bool exists() const override { return m_pub.size() == 64; }
    void generate(std::function<void(const QString &)> done) override;
    QByteArray publicKey() const override { return m_pub; }
    QByteArray sign(const QByteArray &message, QString *error) const override;
    void remove(std::function<void(const QString &)> done) override;
private:
    QByteArray m_pub;
};

} // namespace abp
