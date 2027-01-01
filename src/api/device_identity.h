// SPDX-License-Identifier: MIT
// The device's identity for the pairing gateway (docs/remote-access.md, "Connect through the Oriel gateway"):
// a P-256 keypair that never leaves the device, the fingerprint the owner compares, and the ES256 signatures the gateway
// checks (oriel-gateway docs/API.md: raw 64-byte r||s, base64url without padding, over a "purpose|a|b|nonce|ts" string).
//
// The key lives behind IKeyStore:
//   - SoftwareKeyStore: the 32-byte private key goes to the ITokenStore (OS keychain, or the Keystore-backed vault on Android).
//   - AndroidKeystoreKeyStore (platform/android/device_key_android.*): the key is generated inside the Android Keystore and is
//     not exportable; only sign() crosses into it.
#pragma once
#include "token_store.h"
#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <functional>
#include <memory>

namespace abp {

// What a read of the stored key found. Error is NOT Absent: the store could not be read right now (locked wallet, Secret Service
// not up yet, Keystore busy), so the key may well exist and nothing may be deleted or regenerated because of it.
enum class KeyLoad { Present, Absent, Error };

class IKeyStore {
public:
    virtual ~IKeyStore() = default;
    virtual QString kind() const = 0;                                   // "software" or "android-keystore"
    virtual void load(std::function<void(KeyLoad state, const QString &error)> done) = 0;   // read what is stored; done runs once (error set for KeyLoad::Error)
    virtual bool exists() const = 0;                                    // a usable key is loaded
    virtual void generate(std::function<void(const QString &error)> done) = 0;   // new key, replaces any; error "" when persisted
    virtual QByteArray publicKey() const = 0;                           // 64 bytes: X||Y, big endian ("" when none)
    // 64 bytes r||s over SHA-256(message). Empty and *error set on failure.
    virtual QByteArray sign(const QByteArray &message, QString *error) const = 0;
    virtual void remove(std::function<void(const QString &error)> done) = 0;
};

class SoftwareKeyStore : public IKeyStore {
public:
    explicit SoftwareKeyStore(ITokenStore *store, QString account = QStringLiteral("oriel:gateway-key"));
    QString kind() const override { return QStringLiteral("software"); }
    void load(std::function<void(KeyLoad, const QString &)> done) override;
    bool exists() const override { return m_priv.size() == 32; }
    void generate(std::function<void(const QString &)> done) override;
    QByteArray publicKey() const override { return m_pub; }
    QByteArray sign(const QByteArray &message, QString *error) const override;
    void remove(std::function<void(const QString &)> done) override;
private:
    bool adopt(const QByteArray &priv);
    ITokenStore *m_store;
    QString m_account;
    QByteArray m_priv, m_pub;
};

// The best key store this build has: the Android Keystore on a phone (when it can create the key), the software store elsewhere.
std::unique_ptr<IKeyStore> makeDefaultKeyStore(ITokenStore *tokens);

class DeviceIdentity {
public:
    explicit DeviceIdentity(std::unique_ptr<IKeyStore> keys) : m_keys(std::move(keys)) {}
    IKeyStore *keys() const { return m_keys.get(); }
    bool ready() const { return m_keys && m_keys->exists(); }

    // {"kty":"EC","crv":"P-256","x":..,"y":..} (public part only)
    QJsonObject publicJwk() const;
    // "XXXX-XXXX-XXXX-XXXX-XXXX": first 10 bytes of SHA-256 over the canonical JWK {"crv","kty","x","y"}; equal to the gateway's.
    QString fingerprint() const;
    static QString fingerprintOf(const QByteArray &xy);

    // One signed challenge: purpose | ids | nonce | ts.
    struct Signed { QString nonce; qint64 ts = 0; QString sig; bool ok = false; QString error; };
    Signed signPoll(const QString &deviceId, qint64 ts) const { return finish({QStringLiteral("poll"), deviceId}, newNonce(), ts); }
    Signed signSession(const QString &deviceId, qint64 ts) const { return finish({QStringLiteral("session"), deviceId}, newNonce(), ts); }
    Signed signClaim(const QString &deviceId, qint64 ts) const { return finish({QStringLiteral("claim"), deviceId}, newNonce(), ts); }
    // Invite path (oriel-gateway docs/API.md "Invites"): redeem|token (exactly as sent)|nonce|ts, finish|deviceId|nonce|ts, credentials|deviceId|nonce|ts
    Signed signRedeem(const QString &token, qint64 ts) const { return finish({QStringLiteral("redeem"), token}, newNonce(), ts); }
    Signed signFinish(const QString &deviceId, qint64 ts) const { return finish({QStringLiteral("finish"), deviceId}, newNonce(), ts); }
    Signed signCredentials(const QString &deviceId, qint64 ts) const { return finish({QStringLiteral("credentials"), deviceId}, newNonce(), ts); }
    // approve|approverId|targetId|userCode (exactly as sent)|nonce|ts
    Signed signApprove(const QString &approverId, const QString &targetId, const QString &userCode, qint64 ts) const
    {
        return finish({QStringLiteral("approve"), approverId, targetId, userCode}, newNonce(), ts);
    }
    // Device-management challenges (docs/API.md "Device-signed management"): list-pending|actor|nonce|ts, list-devices|..., deny|actor|target|..., revoke|...
    Signed signListPending(const QString &actorId, qint64 ts) const { return finish({QStringLiteral("list-pending"), actorId}, newNonce(), ts); }
    Signed signListDevices(const QString &actorId, qint64 ts) const { return finish({QStringLiteral("list-devices"), actorId}, newNonce(), ts); }
    Signed signDeny(const QString &actorId, const QString &targetId, qint64 ts) const { return finish({QStringLiteral("deny"), actorId, targetId}, newNonce(), ts); }
    Signed signRevoke(const QString &actorId, const QString &targetId, qint64 ts) const { return finish({QStringLiteral("revoke"), actorId, targetId}, newNonce(), ts); }
    static QString newNonce();
    static QString b64u(const QByteArray &b);

private:
    Signed finish(const QStringList &before, const QString &nonce, qint64 ts) const;
    std::unique_ptr<IKeyStore> m_keys;
};

} // namespace abp
