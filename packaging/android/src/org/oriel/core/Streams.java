// SPDX-License-Identifier: MIT
package org.oriel.core;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;

/** Stream helpers that work on every release back to minSdk 28 (R2-6). */
public final class Streams {
    private Streams() {}

    /**
     * Reads the stream to its end. Replaces InputStream.readAllBytes(): that method is API 33 on Android, so on Android 9 to 12 it
     * throws NoSuchMethodError (an Error, not an IOException), which took down the token vault and with it every sign-in.
     */
    public static byte[] readAll(InputStream in) throws IOException {
        ByteArrayOutputStream out = new ByteArrayOutputStream(Math.max(in.available(), 32));
        byte[] buf = new byte[8192];
        for (int n; (n = in.read(buf)) >= 0; ) out.write(buf, 0, n);
        return out.toByteArray();
    }
}
