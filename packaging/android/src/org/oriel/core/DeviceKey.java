// SPDX-License-Identifier: MIT
package org.oriel.core;

import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyProperties;

import java.security.KeyPairGenerator;
import java.security.KeyStore;
import java.security.PrivateKey;
import java.security.Signature;
import java.security.interfaces.ECPublicKey;
import java.security.spec.ECGenParameterSpec;

import org.oriel.SigFormat;

/**
 * The device key of the Oriel pairing gateway: an EC P-256 key pair created inside the Android Keystore. The private key
 * is not exportable (it cannot be read, only used to sign), so a copied app backup or a rooted file read yields nothing.
 * All methods are static and never throw: failures are an empty result (the C++ side falls back to the software key).
 */
public final class DeviceKey {
    private DeviceKey() {}

    private static final String PROVIDER = "AndroidKeyStore";

    /** True when the Keystore can make EC keys at all (it can, on every supported Android). */
    public static boolean available() {
        try {
            KeyStore.getInstance(PROVIDER).load(null);
            return true;
        } catch (Throwable t) {
            return false;
        }
    }

    /**
     * X||Y (64 bytes, big endian) of the key under `alias`; null when there is no such key; an EMPTY array when the Keystore could
     * not be read (a transient failure). The caller must treat the empty array as an error and keep any pairing: the key is
     * probably still there.
     */
    public static byte[] publicKey(String alias) {
        try {
            KeyStore ks = KeyStore.getInstance(PROVIDER);
            ks.load(null);
            if (!ks.containsAlias(alias)) return null;
            ECPublicKey pub = (ECPublicKey) ks.getCertificate(alias).getPublicKey();
            byte[] out = new byte[64];
            System.arraycopy(SigFormat.fixedWidth(pub.getW().getAffineX().toByteArray(), 32), 0, out, 0, 32);
            System.arraycopy(SigFormat.fixedWidth(pub.getW().getAffineY().toByteArray(), 32), 0, out, 32, 32);
            return out;
        } catch (Throwable t) {
            return new byte[0];
        }
    }

    /** Creates (replacing) the key; "" on success, else a short message. */
    public static String generate(String alias) {
        try {
            KeyStore ks = KeyStore.getInstance(PROVIDER);
            ks.load(null);
            if (ks.containsAlias(alias)) ks.deleteEntry(alias);
            KeyPairGenerator g = KeyPairGenerator.getInstance(KeyProperties.KEY_ALGORITHM_EC, PROVIDER);
            g.initialize(new KeyGenParameterSpec.Builder(alias, KeyProperties.PURPOSE_SIGN)
                .setAlgorithmParameterSpec(new ECGenParameterSpec("secp256r1"))
                .setDigests(KeyProperties.DIGEST_SHA256)
                .build());
            g.generateKeyPair();
            return "";
        } catch (Throwable t) {
            return "device key: " + t.getClass().getSimpleName();
        }
    }

    /** ES256 over `message`: 64 bytes r||s, or null on failure. */
    public static byte[] sign(String alias, byte[] message) {
        try {
            KeyStore ks = KeyStore.getInstance(PROVIDER);
            ks.load(null);
            PrivateKey k = (PrivateKey) ks.getKey(alias, null);
            if (k == null) return null;
            Signature s = Signature.getInstance("SHA256withECDSA");
            s.initSign(k);
            s.update(message);
            return SigFormat.derToRaw(s.sign(), 32);
        } catch (Throwable t) {
            return null;
        }
    }

    public static String remove(String alias) {
        try {
            KeyStore ks = KeyStore.getInstance(PROVIDER);
            ks.load(null);
            if (ks.containsAlias(alias)) ks.deleteEntry(alias);
            return "";
        } catch (Throwable t) {
            return "device key: " + t.getClass().getSimpleName();
        }
    }
}
