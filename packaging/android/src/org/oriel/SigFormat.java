// SPDX-License-Identifier: MIT
package org.oriel;

/** Pure Java: signature encodings for the pairing gateway's device key (the gateway wants raw r||s, the Keystore returns DER). */
public final class SigFormat {
    private SigFormat() {}

    /**
     * Right-aligns a big-endian integer (BigInteger.toByteArray: may carry one sign-padding zero, may be shorter than `size`)
     * into exactly `size` bytes. A longer value keeps its low `size` bytes (only a leading zero is expected to be dropped).
     */
    public static byte[] fixedWidth(byte[] v, int size) {
        byte[] out = new byte[size];
        int start = Math.max(0, v.length - size), n = v.length - start;
        System.arraycopy(v, start, out, size - n, n);
        return out;
    }

    /**
     * Converts a DER ECDSA signature (SEQUENCE { INTEGER r, INTEGER s }) to the fixed-width big-endian r||s the gateway
     * verifies (2 x size bytes; 64 for P-256). Returns null when the input is not a well-formed signature of that size.
     */
    public static byte[] derToRaw(byte[] der, int size) {
        if (der == null || der.length < 8 || der[0] != 0x30) return null;
        int i = 2;
        int seqLen = der[1] & 0xff;
        if ((der[1] & 0x80) != 0) {            // long form length (a P-256 signature needs one length byte at most)
            int n = der[1] & 0x7f;
            if (n != 1 || der.length < 3) return null;
            seqLen = der[2] & 0xff;
            i = 3;
        }
        if (seqLen != der.length - i) return null;
        byte[] out = new byte[2 * size];
        for (int part = 0; part < 2; part++) {
            if (i + 2 > der.length || der[i] != 0x02) return null;
            int len = der[i + 1] & 0xff;
            i += 2;
            if (len == 0 || i + len > der.length) return null;
            int start = i, n = len;
            while (n > 1 && der[start] == 0) { start++; n--; }       // strip the sign-padding zeros
            if (n > size) return null;
            System.arraycopy(der, start, out, part * size + (size - n), n);
            i += len;
        }
        return i == der.length ? out : null;
    }
}
