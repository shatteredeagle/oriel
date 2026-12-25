// SPDX-License-Identifier: MIT
package org.oriel.core;

import android.content.Context;
import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyProperties;
import android.util.Log;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.security.KeyStore;
import java.security.MessageDigest;
import java.util.Arrays;

import javax.crypto.Cipher;
import javax.crypto.KeyGenerator;
import javax.crypto.SecretKey;
import javax.crypto.spec.GCMParameterSpec;

/**
 * Secure token storage (docs/mobile/android-design.md section 7). One AES-256-GCM key lives in the Android Keystore
 * (non-exportable, alias {@link #KEY_ALIAS}); every entry is a file in {@code <filesDir>/oriel-vault/} holding
 * {@code version | ivLength | iv | ciphertext}. The account name is the GCM associated data, so an entry copied to
 * another account's file does not decrypt. File names are the SHA-256 of the account (the account contains the
 * user name and server URL, which should not sit in a directory listing). No plaintext is ever written; nothing here
 * logs a token or an account.
 *
 * All public methods are static, never throw (except {@link #read} on a transient failure), and are safe to call from any thread and any process of the app (each
 * entry is replaced atomically; the Keystore key is shared by the app uid). They return the strings the C++ side
 * expects: see token_store_android.cpp.
 *
 * Survives an app update (keys and files are kept). An entry that can never be decrypted (failed GCM tag, key lost
 * or permanently invalidated, bad format) is deleted and reads as "missing": the user is signed out, not stuck in an
 * error loop. Any other failure is transient and leaves the file alone ({@link #read} then throws).
 */
public final class TokenVault {
    static final String TAG = "OrielTokenVault";
    static final String KEY_ALIAS = "oriel.token.v1";
    static final String DIR = "oriel-vault";
    private static final int FORMAT = 1;
    private static final int GCM_TAG_BITS = 128;
    private static final int IV_LEN = 12;
    private static final Object LOCK = new Object();
    /** The key in use; only the self test changes it, so it never touches the real key. */
    static volatile String alias = KEY_ALIAS;

    private TokenVault() {}

    /**
     * The stored token, or null when there is none or it can never be decrypted (that entry is deleted). A transient
     * failure keeps the entry and throws, so native code reports an error instead of signing the user out.
     */
    public static String read(Context ctx, String account) {
        synchronized (LOCK) {
            File f = null;
            try {
                f = entryFile(ctx, account);
                if (!f.exists()) return null;
                byte[] blob = readAll(f);
                byte[] plain = decrypt(blob, account);
                return new String(plain, StandardCharsets.UTF_8);
            } catch (Exception e) {
                if (VaultErrors.isPermanent(e)) {
                    // No retry can decrypt it: the entry is gone, the user signs in again.
                    Log.w(TAG, "entry unreadable, removing it (" + e.getClass().getSimpleName() + ")");
                    if (f != null) f.delete();
                    return null;
                }
                // Transient (Keystore busy or locked, I/O error): keep the file and report an error. The JNI caller sees
                // the exception and the C++ vault turns it into a store error, not into "missing".
                Log.w(TAG, "entry read failed, keeping it (" + e.getClass().getSimpleName() + ")");
                throw new IllegalStateException("token vault temporarily unavailable (" + e.getClass().getSimpleName() + ")");
            }
        }
    }

    /** "" on success, otherwise a short message without any secret. */
    public static String write(Context ctx, String account, String token) {
        synchronized (LOCK) {
            try {
                File f = entryFile(ctx, account);
                File dir = f.getParentFile();
                if (!dir.isDirectory() && !dir.mkdirs() && !dir.isDirectory()) return "cannot create vault directory";
                byte[] blob = encrypt(token.getBytes(StandardCharsets.UTF_8), account);
                File tmp = new File(dir, f.getName() + ".tmp");
                try (FileOutputStream out = new FileOutputStream(tmp)) {
                    out.write(blob);
                    out.getFD().sync();
                }
                Files.move(tmp.toPath(), f.toPath(), StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
                return "";
            } catch (Exception e) {
                Log.w(TAG, "write failed: " + e.getClass().getSimpleName());
                return "keystore write failed (" + e.getClass().getSimpleName() + ")";
            }
        }
    }

    /** "" on success (also when there was nothing to remove). */
    public static String remove(Context ctx, String account) {
        synchronized (LOCK) {
            try {
                File f = entryFile(ctx, account);
                if (f.exists() && !f.delete()) return "cannot delete entry";
                return "";
            } catch (Exception e) {
                return "vault remove failed (" + e.getClass().getSimpleName() + ")";
            }
        }
    }

    // ---- format and crypto (package-private so the self test can exercise them) ----

    static byte[] encrypt(byte[] plain, String account) throws Exception {
        Cipher c = Cipher.getInstance("AES/GCM/NoPadding");
        c.init(Cipher.ENCRYPT_MODE, key(true));
        c.updateAAD(account.getBytes(StandardCharsets.UTF_8));
        byte[] iv = c.getIV();
        byte[] ct = c.doFinal(plain);
        return pack(iv, ct);
    }

    static byte[] decrypt(byte[] blob, String account) throws Exception {
        if (blob.length < 2 + IV_LEN + GCM_TAG_BITS / 8 || blob[0] != FORMAT) throw new VaultErrors.Permanent("bad format");
        int ivLen = blob[1] & 0xff;
        if (ivLen != IV_LEN || blob.length < 2 + ivLen) throw new VaultErrors.Permanent("bad iv");
        byte[] iv = Arrays.copyOfRange(blob, 2, 2 + ivLen);
        byte[] ct = Arrays.copyOfRange(blob, 2 + ivLen, blob.length);
        Cipher c = Cipher.getInstance("AES/GCM/NoPadding");
        c.init(Cipher.DECRYPT_MODE, key(false), new GCMParameterSpec(GCM_TAG_BITS, iv));
        c.updateAAD(account.getBytes(StandardCharsets.UTF_8));
        return c.doFinal(ct);
    }

    static byte[] pack(byte[] iv, byte[] ct) {
        byte[] out = new byte[2 + iv.length + ct.length];
        out[0] = FORMAT;
        out[1] = (byte) iv.length;
        System.arraycopy(iv, 0, out, 2, iv.length);
        System.arraycopy(ct, 0, out, 2 + iv.length, ct.length);
        return out;
    }

    private static SecretKey key(boolean create) throws Exception {
        KeyStore ks = KeyStore.getInstance("AndroidKeyStore");
        ks.load(null);
        SecretKey k = (SecretKey) ks.getKey(alias, null);
        if (k != null) return k;
        if (!create) throw new VaultErrors.Permanent("key missing");
        KeyGenerator g = KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, "AndroidKeyStore");
        g.init(new KeyGenParameterSpec.Builder(alias, KeyProperties.PURPOSE_ENCRYPT | KeyProperties.PURPOSE_DECRYPT)
                .setBlockModes(KeyProperties.BLOCK_MODE_GCM)
                .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE)
                .setKeySize(256)
                .build());
        return g.generateKey();
    }

    static File entryFile(Context ctx, String account) throws Exception {
        MessageDigest md = MessageDigest.getInstance("SHA-256");
        byte[] h = md.digest(account.getBytes(StandardCharsets.UTF_8));
        StringBuilder sb = new StringBuilder(64);
        for (byte b : h) sb.append(String.format("%02x", b));
        return new File(new File(ctx.getFilesDir(), DIR), sb + ".tok");
    }

    private static byte[] readAll(File f) throws Exception {
        try (FileInputStream in = new FileInputStream(f)) {
            return Streams.readAll(in);
        }
    }

    /** Test hook: forget the Keystore key (simulates a restore to another device). */
    static void deleteKeyForTest() throws Exception {
        KeyStore ks = KeyStore.getInstance("AndroidKeyStore");
        ks.load(null);
        ks.deleteEntry(alias);
    }
}
