// SPDX-License-Identifier: MIT
// The device key inside the Android Keystore (org.oriel.core.DeviceKey, packaging/android): an EC P-256 key that is created
// there and cannot be exported; sign() is a Keystore operation. Android only; elsewhere create() returns null.
#pragma once
#include "../../device_identity.h"

namespace abp {

class AndroidKeystoreKeyStore : public IKeyStore {
public:
    // null when this is not Android or the Keystore cannot make EC keys (the caller falls back to SoftwareKeyStore).
    static std::unique_ptr<IKeyStore> create();
    QString kind() const override { return QStringLiteral("android-keystore"); }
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
