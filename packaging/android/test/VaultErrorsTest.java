// SPDX-License-Identifier: MIT
package org.oriel.core;

import java.io.IOException;
import java.security.GeneralSecurityException;
import java.security.UnrecoverableKeyException;
import javax.crypto.AEADBadTagException;

/** Plain-JDK test of the delete-or-keep decision of TokenVault.read (review A1). */
public final class VaultErrorsTest {
    static int fails;
    static void check(String n, boolean ok) { System.out.println((ok ? "ok   " : "FAIL ") + n); if (!ok) fails++; }

    static class KeyPermanentlyInvalidatedException extends GeneralSecurityException {}

    public static void main(String[] a) {
        check("bad GCM tag is permanent", VaultErrors.isPermanent(new AEADBadTagException("tag")));
        check("bad format is permanent", VaultErrors.isPermanent(new VaultErrors.Permanent("bad format")));
        check("wrapped bad tag is permanent", VaultErrors.isPermanent(new RuntimeException(new AEADBadTagException())));
        check("I/O error is transient", !VaultErrors.isPermanent(new IOException("read")));
        check("unrecoverable key (keystore busy) is transient", !VaultErrors.isPermanent(new UnrecoverableKeyException()));
        check("generic runtime error is transient", !VaultErrors.isPermanent(new IllegalStateException("keystore")));
        check("null is transient", !VaultErrors.isPermanent(null));
        // The Android class is matched by its full name; a look-alike in another package is not.
        check("look-alike class is not matched", !VaultErrors.isPermanent(new KeyPermanentlyInvalidatedException()));
        if (fails > 0) { System.out.println(fails + " failed"); System.exit(1); }
        System.out.println("VaultErrorsTest passed");
    }
}
