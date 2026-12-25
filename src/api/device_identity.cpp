// SPDX-License-Identifier: MIT
#include "device_identity.h"
#include "platform/android/device_key_android.h"
#ifdef Q_OS_IOS
#include "platform/ios/apple_keychain.h"
#endif
extern "C" {
#include "uECC.h"
}
#include <QCryptographicHash>
#include <QRandomGenerator>

namespace abp {

QString DeviceIdentity::b64u(const QByteArray &b)
{
    return QString::fromLatin1(b.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

QString DeviceIdentity::newNonce()
{
    QByteArray n(24, 0);
    QRandomGenerator::system()->fillRange(reinterpret_cast<quint32 *>(n.data()), n.size() / 4);
    return b64u(n);   // 32 chars, the gateway wants 16..64
}

// micro-ecc draws its random numbers (key generation, the per-signature k) from here: the operating system's generator.
static int systemRng(uint8_t *dest, unsigned size)
{
    QRandomGenerator *g = QRandomGenerator::system();
    for (unsigned i = 0; i < size; i += 4) {
        const quint32 r = g->generate();
        for (unsigned j = 0; j < 4 && i + j < size; ++j) dest[i + j] = uint8_t(r >> (8 * j));
    }
    return 1;
}
static void useSystemRng() { uECC_set_rng(&systemRng); }

// ---- SoftwareKeyStore ---------------------------------------------------------------------------------------------

SoftwareKeyStore::SoftwareKeyStore(ITokenStore *store, QString account) : m_store(store), m_account(std::move(account)) {}

bool SoftwareKeyStore::adopt(const QByteArray &priv)
{
    if (priv.size() != 32) return false;
    QByteArray pub(64, 0);
    if (!uECC_compute_public_key(reinterpret_cast<const uint8_t *>(priv.constData()), reinterpret_cast<uint8_t *>(pub.data()), uECC_secp256r1())) return false;
    m_priv = priv;
    m_pub = pub;
    return true;
}

void SoftwareKeyStore::load(std::function<void(KeyLoad, const QString &)> done)
{
    m_store->read(m_account, [this, done](const QString &v, const QString &err) {
        if (!err.isEmpty()) {   // the store could not be read: say so, never "no key" (the wallet may only be locked)
            m_priv.clear();
            m_pub.clear();
            done(KeyLoad::Error, err);
            return;
        }
        const QByteArray raw = QByteArray::fromBase64(v.toLatin1(), QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
        if (!v.isEmpty() && !adopt(raw)) { m_priv.clear(); m_pub.clear(); }   // an entry that is not a key reads as absent
        done(exists() ? KeyLoad::Present : KeyLoad::Absent, {});
    });
}

void SoftwareKeyStore::generate(std::function<void(const QString &)> done)
{
    QByteArray pub(64, 0), priv(32, 0);
    useSystemRng();
    if (!uECC_make_key(reinterpret_cast<uint8_t *>(pub.data()), reinterpret_cast<uint8_t *>(priv.data()), uECC_secp256r1())) {
        done(QStringLiteral("could not generate a key"));
        return;
    }
    m_priv = priv;
    m_pub = pub;
    m_store->write(m_account, DeviceIdentity::b64u(priv), [done](const QString &e) { done(e); });
}

QByteArray SoftwareKeyStore::sign(const QByteArray &message, QString *error) const
{
    if (!exists()) { if (error) *error = QStringLiteral("no device key"); return {}; }
    QByteArray sig(64, 0);
    const QByteArray hash = QCryptographicHash::hash(message, QCryptographicHash::Sha256);
    useSystemRng();
    if (!uECC_sign(reinterpret_cast<const uint8_t *>(m_priv.constData()), reinterpret_cast<const uint8_t *>(hash.constData()),
                   unsigned(hash.size()), reinterpret_cast<uint8_t *>(sig.data()), uECC_secp256r1())) {
        if (error) *error = QStringLiteral("signing failed");
        return {};
    }
    return sig;
}

void SoftwareKeyStore::remove(std::function<void(const QString &)> done)
{
    m_priv.fill(0);
    m_priv.clear();
    m_pub.clear();
    m_store->remove(m_account, [done](const QString &e) { done(e); });
}

std::unique_ptr<IKeyStore> makeDefaultKeyStore(ITokenStore *tokens)
{
#ifdef Q_OS_ANDROID
    if (auto ks = AndroidKeystoreKeyStore::create()) return ks;
#endif
#ifdef Q_OS_IOS
    if (auto ks = SecureEnclaveKeyStore::create()) return ks;   // null on the simulator: the software key goes to the Keychain
#endif
    return std::make_unique<SoftwareKeyStore>(tokens);
}

// ---- DeviceIdentity -----------------------------------------------------------------------------------------------

QJsonObject DeviceIdentity::publicJwk() const
{
    if (!ready()) return {};
    const QByteArray xy = m_keys->publicKey();
    return {{"kty", "EC"}, {"crv", "P-256"}, {"x", b64u(xy.left(32))}, {"y", b64u(xy.mid(32, 32))}};
}

QString DeviceIdentity::fingerprintOf(const QByteArray &xy)
{
    // JSON.stringify({crv,kty,x,y}) in exactly that key order, no spaces (what the gateway hashes).
    const QByteArray canon = QByteArrayLiteral("{\"crv\":\"P-256\",\"kty\":\"EC\",\"x\":\"") + b64u(xy.left(32)).toLatin1() +
                             QByteArrayLiteral("\",\"y\":\"") + b64u(xy.mid(32, 32)).toLatin1() + QByteArrayLiteral("\"}");
    const QByteArray hex = QCryptographicHash::hash(canon, QCryptographicHash::Sha256).left(10).toHex().toUpper();
    QStringList groups;
    for (int i = 0; i < hex.size(); i += 4) groups << QString::fromLatin1(hex.mid(i, 4));
    return groups.join(QLatin1Char('-'));
}

QString DeviceIdentity::fingerprint() const { return ready() ? fingerprintOf(m_keys->publicKey()) : QString(); }

DeviceIdentity::Signed DeviceIdentity::finish(const QStringList &before, const QString &nonce, qint64 ts) const
{
    Signed s;
    s.nonce = nonce;
    s.ts = ts;
    if (!ready()) { s.error = QStringLiteral("no device key"); return s; }
    const QString msg = (before + QStringList{nonce, QString::number(ts)}).join(QLatin1Char('|'));
    const QByteArray sig = m_keys->sign(msg.toUtf8(), &s.error);
    if (sig.size() != 64) return s;
    s.sig = b64u(sig);
    s.ok = true;
    return s;
}

} // namespace abp
