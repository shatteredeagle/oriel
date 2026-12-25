// SPDX-License-Identifier: MIT
#include "apple_keychain.h"
#include "../../sig_format.h"

#include <TargetConditionals.h>
#import <Foundation/Foundation.h>
#import <Security/Security.h>

namespace abp {

namespace {

QString osErr(OSStatus st)
{
    CFStringRef m = SecCopyErrorMessageString(st, nullptr);
    QString s = m ? QString::fromCFString(m) : QString();
    if (m) CFRelease(m);
    return QStringLiteral("Keychain error %1%2").arg(int(st)).arg(s.isEmpty() ? QString() : QStringLiteral(": ") + s);
}

class KeychainVault : public IVault {
public:
    explicit KeychainVault(QString service) : m_service(std::move(service)) {}

    bool get(const QString &account, QString *token, QString *error) override
    {
        NSMutableDictionary *q = base(account);
        q[(__bridge id)kSecReturnData] = @YES;
        q[(__bridge id)kSecMatchLimit] = (__bridge id)kSecMatchLimitOne;
        CFTypeRef out = nullptr;
        const OSStatus st = SecItemCopyMatching((__bridge CFDictionaryRef)q, &out);
        if (st == errSecItemNotFound) { token->clear(); return true; }
        if (st != errSecSuccess) { if (error) *error = osErr(st); return false; }
        NSData *d = (__bridge_transfer NSData *)out;
        *token = QString::fromUtf8(reinterpret_cast<const char *>(d.bytes), int(d.length));
        return true;
    }

    bool put(const QString &account, const QString &token, QString *error) override
    {
        NSData *data = token.toUtf8().toNSData();
        NSMutableDictionary *q = base(account);
        NSDictionary *update = @{(__bridge id)kSecValueData: data};
        OSStatus st = SecItemUpdate((__bridge CFDictionaryRef)q, (__bridge CFDictionaryRef)update);
        if (st == errSecItemNotFound) {
            q[(__bridge id)kSecValueData] = data;
            q[(__bridge id)kSecAttrAccessible] = (__bridge id)kSecAttrAccessibleAfterFirstUnlockThisDeviceOnly;
            st = SecItemAdd((__bridge CFDictionaryRef)q, nullptr);
        }
        if (st != errSecSuccess) { if (error) *error = osErr(st); return false; }
        return true;
    }

    bool del(const QString &account, QString *error) override
    {
        const OSStatus st = SecItemDelete((__bridge CFDictionaryRef)base(account));
        if (st != errSecSuccess && st != errSecItemNotFound) { if (error) *error = osErr(st); return false; }
        return true;
    }

private:
    NSMutableDictionary *base(const QString &account) const
    {
        return [@{(__bridge id)kSecClass: (__bridge id)kSecClassGenericPassword,
                  (__bridge id)kSecAttrService: m_service.toNSString(),
                  (__bridge id)kSecAttrAccount: account.toNSString()} mutableCopy];
    }
    QString m_service;
};

NSData *keyTag() { return [@"org.oriel.client.gateway-key" dataUsingEncoding:NSUTF8StringEncoding]; }

// The stored private key (a reference; for the Secure Enclave the key itself never leaves the chip). nullptr when absent or unreadable;
// *status (when given) tells which: errSecItemNotFound is absent, anything else is an error.
SecKeyRef findKey(OSStatus *status = nullptr)
{
    NSDictionary *q = @{(__bridge id)kSecClass: (__bridge id)kSecClassKey,
                        (__bridge id)kSecAttrApplicationTag: keyTag(),
                        (__bridge id)kSecAttrKeyType: (__bridge id)kSecAttrKeyTypeECSECPrimeRandom,
                        (__bridge id)kSecReturnRef: @YES};
    CFTypeRef out = nullptr;
    const OSStatus st = SecItemCopyMatching((__bridge CFDictionaryRef)q, &out);
    if (status) *status = st;
    if (st != errSecSuccess) return nullptr;
    return (SecKeyRef)out;   // +1
}

QByteArray publicOf(SecKeyRef priv)
{
    SecKeyRef pub = SecKeyCopyPublicKey(priv);
    if (!pub) return {};
    CFErrorRef err = nullptr;
    CFDataRef ext = SecKeyCopyExternalRepresentation(pub, &err);
    CFRelease(pub);
    if (!ext) { if (err) CFRelease(err); return {}; }
    QByteArray b(reinterpret_cast<const char *>(CFDataGetBytePtr(ext)), int(CFDataGetLength(ext)));
    CFRelease(ext);
    return b.size() == 65 && uchar(b[0]) == 0x04 ? b.mid(1) : QByteArray();   // 04 || X || Y
}

} // namespace

namespace ios {
std::unique_ptr<IVault> createKeychainVault(const QString &service) { return std::make_unique<KeychainVault>(service); }
ITokenStore *createAppleTokenStore(QObject *parent)
{
    return new VaultTokenStore(createKeychainVault(QStringLiteral("oriel")), parent);
}
} // namespace ios

std::unique_ptr<IKeyStore> SecureEnclaveKeyStore::create()
{
#if TARGET_OS_SIMULATOR || !TARGET_OS_IOS
    return nullptr;   // no Secure Enclave: the caller uses the software key store
#else
    return std::unique_ptr<IKeyStore>(new SecureEnclaveKeyStore);
#endif
}

void SecureEnclaveKeyStore::load(std::function<void(KeyLoad, const QString &)> done)
{
    m_pub.clear();
    OSStatus st = errSecSuccess;
    if (SecKeyRef k = findKey(&st)) {
        m_pub = publicOf(k);
        CFRelease(k);
        if (exists()) { done(KeyLoad::Present, {}); return; }
        done(KeyLoad::Error, QStringLiteral("device key not readable"));
        return;
    }
    // errSecItemNotFound: no key. Anything else (device locked before first unlock, interaction not allowed, ...) is an error:
    // the key is probably there, and the caller must neither delete the pairing nor make a new key.
    if (st == errSecItemNotFound) done(KeyLoad::Absent, {});
    else done(KeyLoad::Error, osErr(st));
}

void SecureEnclaveKeyStore::generate(std::function<void(const QString &)> done)
{
    // Replace any older key.
    SecItemDelete((__bridge CFDictionaryRef) @{(__bridge id)kSecClass: (__bridge id)kSecClassKey,
                                               (__bridge id)kSecAttrApplicationTag: keyTag()});
    m_pub.clear();
    CFErrorRef cfErr = nullptr;
    // No user-presence flag: the gateway polls and signs in the background, with the phone locked.
    SecAccessControlRef ac = SecAccessControlCreateWithFlags(kCFAllocatorDefault, kSecAttrAccessibleAfterFirstUnlockThisDeviceOnly,
                                                             kSecAccessControlPrivateKeyUsage, &cfErr);
    if (!ac) { done(QStringLiteral("device key: cannot create access control")); if (cfErr) CFRelease(cfErr); return; }
    NSDictionary *attrs = @{(__bridge id)kSecAttrKeyType: (__bridge id)kSecAttrKeyTypeECSECPrimeRandom,
                            (__bridge id)kSecAttrKeySizeInBits: @256,
                            (__bridge id)kSecAttrTokenID: (__bridge id)kSecAttrTokenIDSecureEnclave,
                            (__bridge id)kSecPrivateKeyAttrs: @{(__bridge id)kSecAttrIsPermanent: @YES,
                                                                (__bridge id)kSecAttrApplicationTag: keyTag(),
                                                                (__bridge id)kSecAttrAccessControl: (__bridge id)ac}};
    SecKeyRef k = SecKeyCreateRandomKey((__bridge CFDictionaryRef)attrs, &cfErr);
    CFRelease(ac);
    if (!k) {
        QString e = QStringLiteral("device key: the Secure Enclave refused to create a key");
        if (cfErr) { e += QStringLiteral(" (") + QString::fromNSString(((__bridge NSError *)cfErr).localizedDescription) + QLatin1Char(')'); CFRelease(cfErr); }
        done(e);
        return;
    }
    m_pub = publicOf(k);
    CFRelease(k);
    done(exists() ? QString() : QStringLiteral("device key: public key not readable after generation"));
}

QByteArray SecureEnclaveKeyStore::sign(const QByteArray &message, QString *error) const
{
    SecKeyRef k = findKey();
    if (!k) { if (error) *error = QStringLiteral("no device key"); return {}; }
    CFErrorRef cfErr = nullptr;
    CFDataRef der = SecKeyCreateSignature(k, kSecKeyAlgorithmECDSASignatureMessageX962SHA256,
                                          (__bridge CFDataRef)message.toNSData(), &cfErr);
    CFRelease(k);
    if (!der) {
        if (error) *error = QStringLiteral("the Secure Enclave refused to sign");
        if (cfErr) CFRelease(cfErr);
        return {};
    }
    const QByteArray raw = sigformat::derToRaw64(QByteArray(reinterpret_cast<const char *>(CFDataGetBytePtr(der)), int(CFDataGetLength(der))));
    CFRelease(der);
    if (raw.size() != 64) { if (error) *error = QStringLiteral("unexpected signature encoding"); return {}; }
    return raw;
}

void SecureEnclaveKeyStore::remove(std::function<void(const QString &)> done)
{
    m_pub.clear();
    const OSStatus st = SecItemDelete((__bridge CFDictionaryRef) @{(__bridge id)kSecClass: (__bridge id)kSecClassKey,
                                                                    (__bridge id)kSecAttrApplicationTag: keyTag()});
    done(st == errSecSuccess || st == errSecItemNotFound ? QString() : osErr(st));
}

} // namespace abp
