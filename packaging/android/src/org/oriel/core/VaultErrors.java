// SPDX-License-Identifier: MIT
package org.oriel.core;

import javax.crypto.AEADBadTagException;

/**
 * Which failures of {@link TokenVault#read} mean "this entry can never be decrypted again" (delete it, the user signs in
 * again) and which are transient (keep the file, report an error, try again later). Pure Java so a plain JDK can test it.
 */
final class VaultErrors {
    private VaultErrors() {}

    /** The blob is not in our format, or its key is gone: no retry can help. */
    static final class Permanent extends IllegalStateException {
        Permanent(String m) { super(m); }
    }

    /** True only for a failed authentication tag, a permanently invalidated key, or a bad format / lost key. */
    static boolean isPermanent(Throwable t) {
        for (int depth = 0; t != null && depth < 8; depth++, t = t.getCause()) {
            if (t instanceof AEADBadTagException || t instanceof Permanent) return true;
            // android.security.keystore.KeyPermanentlyInvalidatedException, matched by name so this class needs no android.jar.
            if (t.getClass().getName().equals("android.security.keystore.KeyPermanentlyInvalidatedException")) return true;
        }
        return false;
    }
}
