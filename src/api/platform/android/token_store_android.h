// SPDX-License-Identifier: MIT
// Android token store: ITokenStore over a small blocking key/value "vault". On a device the vault is the Java
// TokenVault (AES-GCM key in the Android Keystore, ciphertext in app-private files, see
// packaging/android/src/org/oriel/core/TokenVault.java) reached through JNI. The store itself (error mapping, the
// "undecryptable means signed out" rule, call marshalling) is plain Qt and is tested on a desktop with a fake vault.
#pragma once
#include "token_store.h"
#include <memory>
#include <QObject>

namespace abp {

// Blocking vault. Calls are short (a Keystore operation), made on the caller's thread.
class IVault {
public:
    virtual ~IVault() = default;
    // Reads `account`. A missing or undecryptable entry is NOT an error: returns true with an empty token (the vault
    // removes an undecryptable entry itself). Returns false and sets *error only for a real failure.
    virtual bool get(const QString &account, QString *token, QString *error) = 0;
    virtual bool put(const QString &account, const QString &token, QString *error) = 0;
    virtual bool del(const QString &account, QString *error) = 0;   // deleting a missing entry succeeds
};

class VaultTokenStore : public QObject, public ITokenStore {
    Q_OBJECT
public:
    explicit VaultTokenStore(std::unique_ptr<IVault> vault, QObject *parent = nullptr);
    void read(const QString &account, std::function<void(const QString &, const QString &)> cb) override;
    void write(const QString &account, const QString &token, std::function<void(const QString &)> cb) override;
    void remove(const QString &account, std::function<void(const QString &)> cb) override;
private:
    std::unique_ptr<IVault> m_vault;
};

#ifdef Q_OS_ANDROID
namespace android {
// The Keystore-backed store. Owned by `parent`. Never returns null.
ITokenStore *createAndroidTokenStore(QObject *parent);
} // namespace android
#endif

} // namespace abp
