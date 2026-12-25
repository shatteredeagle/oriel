// SPDX-License-Identifier: MIT
package org.oriel.core;

import android.content.Context;

import java.io.File;
import java.io.FileInputStream;
import java.nio.charset.StandardCharsets;

/**
 * On-device test of {@link TokenVault}: run from the A2 harness (tools/android-harness/a2-harness) with
 * {@code adb shell am broadcast -a org.oriel.a2harness.CMD --es cmd vaulttest}. Returns a report; the last line is
 * PASS or FAIL. Uses accounts under "selftest:" and removes them again; touches no real entry.
 */
public final class TokenVaultSelfTest {
    private TokenVaultSelfTest() {}

    private static final String A = "selftest:alice@http://host:1";
    private static final String B = "selftest:bob@http://host:1";
    private static final String AR = A + "#refresh";

    public static String run(Context ctx) {
        StringBuilder log = new StringBuilder();
        boolean ok = true;
        TokenVault.alias = "oriel.token.selftest";   // never the real key: the test deletes its key
        try {
            TokenVault.remove(ctx, A); TokenVault.remove(ctx, B); TokenVault.remove(ctx, AR);
            ok &= check(log, "missing reads null", TokenVault.read(ctx, A) == null);
            ok &= check(log, "write ok", TokenVault.write(ctx, A, "tokenA-é中").isEmpty());
            ok &= check(log, "round trip (unicode)", "tokenA-é中".equals(TokenVault.read(ctx, A)));
            ok &= check(log, "refresh entry independent", TokenVault.write(ctx, AR, "refreshA").isEmpty()
                    && "refreshA".equals(TokenVault.read(ctx, AR)) && "tokenA-é中".equals(TokenVault.read(ctx, A)));
            ok &= check(log, "overwrite", TokenVault.write(ctx, A, "tokenA2").isEmpty() && "tokenA2".equals(TokenVault.read(ctx, A)));
            // No plaintext on disk
            File f = TokenVault.entryFile(ctx, A);
            byte[] raw = readAll(f);
            ok &= check(log, "no plaintext in file", indexOf(raw, "tokenA2".getBytes(StandardCharsets.UTF_8)) < 0);
            ok &= check(log, "file name hides the account", !f.getName().contains("alice"));
            // Two writes differ (random IV)
            TokenVault.write(ctx, A, "tokenA2");
            ok &= check(log, "fresh IV per write", !java.util.Arrays.equals(raw, readAll(f)));
            // Swapping an entry onto another account must not decrypt (AAD binds the account)
            File fb = TokenVault.entryFile(ctx, B);
            fb.getParentFile().mkdirs();
            java.nio.file.Files.copy(f.toPath(), fb.toPath(), java.nio.file.StandardCopyOption.REPLACE_EXISTING);
            ok &= check(log, "entry bound to its account", TokenVault.read(ctx, B) == null && !fb.exists());
            // Corrupt entry reads as signed out and is removed
            TokenVault.write(ctx, A, "tokenA3");
            byte[] bad = readAll(f); bad[bad.length - 1] ^= 1;
            try (java.io.FileOutputStream o = new java.io.FileOutputStream(f)) { o.write(bad); }
            ok &= check(log, "corrupt entry => signed out", TokenVault.read(ctx, A) == null && !f.exists());
            // Key lost (restore to another device): entry unreadable, no error loop, new write works
            TokenVault.write(ctx, A, "tokenA4");
            TokenVault.deleteKeyForTest();
            ok &= check(log, "key lost => signed out", TokenVault.read(ctx, A) == null);
            ok &= check(log, "write after key loss works", TokenVault.write(ctx, A, "tokenA5").isEmpty() && "tokenA5".equals(TokenVault.read(ctx, A)));
            ok &= check(log, "remove", TokenVault.remove(ctx, A).isEmpty() && TokenVault.read(ctx, A) == null && TokenVault.remove(ctx, A).isEmpty());
            TokenVault.remove(ctx, AR);
        } catch (Throwable t) {
            ok = false;
            log.append("EXCEPTION ").append(t.getClass().getName()).append(": ").append(t.getMessage()).append('\n');
        }
        try { TokenVault.deleteKeyForTest(); } catch (Throwable ignored) { }
        TokenVault.alias = TokenVault.KEY_ALIAS;
        log.append(ok ? "PASS" : "FAIL");
        return log.toString();
    }

    private static boolean check(StringBuilder log, String name, boolean cond) {
        log.append(cond ? "ok   " : "FAIL ").append(name).append('\n');
        return cond;
    }

    private static byte[] readAll(File f) throws Exception {
        try (FileInputStream in = new FileInputStream(f)) { return Streams.readAll(in); }
    }

    private static int indexOf(byte[] hay, byte[] needle) {
        outer:
        for (int i = 0; i + needle.length <= hay.length; i++) {
            for (int j = 0; j < needle.length; j++) if (hay[i + j] != needle[j]) continue outer;
            return i;
        }
        return -1;
    }
}
