// SPDX-License-Identifier: MIT
// The Android Keystore signs ECDSA as DER; the gateway wants raw 64-byte r||s. Edge cases of that conversion (odd lengths, leading
// zeros, high bit set) and a round trip against real JDK signatures. Run: packaging/android/test/run.sh
import java.math.BigInteger;
import java.security.KeyPair;
import java.security.KeyPairGenerator;
import java.security.Signature;
import java.security.interfaces.ECPublicKey;
import java.security.spec.ECGenParameterSpec;
import java.util.Arrays;
import org.oriel.SigFormat;

public class SigFormatTest {
    static int failed = 0;
    static void check(boolean ok, String what) {
        if (!ok) { failed++; System.out.println("FAIL: " + what); } else System.out.println("ok:   " + what);
    }

    static byte[] der(byte[] r, byte[] s) {
        byte[] out = new byte[6 + r.length + s.length];
        out[0] = 0x30; out[1] = (byte) (4 + r.length + s.length);
        out[2] = 0x02; out[3] = (byte) r.length;
        System.arraycopy(r, 0, out, 4, r.length);
        out[4 + r.length] = 0x02; out[5 + r.length] = (byte) s.length;
        System.arraycopy(s, 0, out, 6 + r.length, s.length);
        return out;
    }
    static byte[] filled(int n, int v) { byte[] b = new byte[n]; Arrays.fill(b, (byte) v); return b; }
    static byte[] cat(byte[] a, byte[] b) { byte[] o = Arrays.copyOf(a, a.length + b.length); System.arraycopy(b, 0, o, a.length, b.length); return o; }

    public static void main(String[] args) throws Exception {
        // r short (31 bytes, so the signature's first integer has a leading zero byte in the 32-byte form), s full width
        byte[] r31 = filled(31, 0x11), s32 = filled(32, 0x22);
        byte[] raw = SigFormat.derToRaw(der(r31, s32), 32);
        check(raw != null && raw.length == 64 && raw[0] == 0 && Arrays.equals(Arrays.copyOfRange(raw, 1, 32), r31) && Arrays.equals(Arrays.copyOfRange(raw, 32, 64), s32),
            "31-byte r is left padded to 32 bytes");
        // high bit set: DER prepends 0x00 (33 bytes), the raw form drops it
        byte[] r33 = cat(new byte[] {0}, filled(32, 0xf0)), s33 = cat(new byte[] {0}, filled(32, 0x81));
        raw = SigFormat.derToRaw(der(r33, s33), 32);
        check(raw != null && Arrays.equals(Arrays.copyOfRange(raw, 0, 32), filled(32, 0xf0)) && Arrays.equals(Arrays.copyOfRange(raw, 32, 64), filled(32, 0x81)),
            "33-byte r and s (sign padding) lose the zero");
        // tiny values
        raw = SigFormat.derToRaw(der(new byte[] {1}, new byte[] {2}), 32);
        check(raw != null && raw[31] == 1 && raw[63] == 2 && raw[0] == 0 && raw[32] == 0, "one-byte r and s");
        // odd lengths on both sides, mixed
        for (int lr = 1; lr <= 32; lr++) {
            for (int ls = 1; ls <= 32; ls++) {
                byte[] r = filled(lr, 0x7f), s = filled(ls, 0x70);
                byte[] out = SigFormat.derToRaw(der(r, s), 32);
                byte[] want = new byte[64];
                System.arraycopy(r, 0, want, 32 - lr, lr);
                System.arraycopy(s, 0, want, 64 - ls, ls);
                if (out == null || !Arrays.equals(out, want)) { check(false, "lengths " + lr + "/" + ls); return; }
            }
        }
        check(true, "every r/s length from 1 to 32 bytes");
        // a redundant leading zero on a value whose next byte has no high bit is still accepted (lenient, same number)
        raw = SigFormat.derToRaw(der(cat(new byte[] {0}, filled(4, 0x01)), s32), 32);
        check(raw != null && raw[31] == 1 && raw[28] == 1 && raw[27] == 0, "redundant zero padding is tolerated");
        // rejections: too wide, wrong tags, trailing bytes, truncation, zero length, negative-sized lengths
        check(SigFormat.derToRaw(der(filled(33, 0x11), s32), 32) == null, "33 significant bytes do not fit");
        byte[] bad = der(r31, s32); bad[0] = 0x31;
        check(SigFormat.derToRaw(bad, 32) == null, "not a SEQUENCE");
        bad = der(r31, s32); bad[2] = 0x03;
        check(SigFormat.derToRaw(bad, 32) == null, "first element not an INTEGER");
        bad = der(r31, s32); bad[4 + 31] = 0x04;
        check(SigFormat.derToRaw(bad, 32) == null, "second element not an INTEGER");
        check(SigFormat.derToRaw(cat(der(r31, s32), new byte[] {0}), 32) == null, "trailing byte");
        check(SigFormat.derToRaw(Arrays.copyOf(der(r31, s32), 40), 32) == null, "truncated");
        bad = der(r31, s32); bad[3] = 0;
        check(SigFormat.derToRaw(bad, 32) == null, "zero-length INTEGER");
        bad = der(r31, s32); bad[3] = (byte) 0xff;
        check(SigFormat.derToRaw(bad, 32) == null, "INTEGER longer than the buffer");
        check(SigFormat.derToRaw(new byte[0], 32) == null, "empty input");

        // fixedWidth: what DeviceKey does to BigInteger.toByteArray for the public coordinates
        check(Arrays.equals(SigFormat.fixedWidth(cat(new byte[] {0}, filled(32, 0x99)), 32), filled(32, 0x99)), "33-byte coordinate with sign zero");
        byte[] short5 = SigFormat.fixedWidth(new byte[] {1, 2, 3, 4, 5}, 32);
        check(short5.length == 32 && short5[27] == 1 && short5[31] == 5 && short5[0] == 0, "short coordinate is left padded");
        check(Arrays.equals(SigFormat.fixedWidth(filled(32, 5), 32), filled(32, 5)), "exact width unchanged");

        // real signatures: convert the JDK's DER to r||s, rebuild a DER from the raw halves independently, and verify it
        KeyPairGenerator g = KeyPairGenerator.getInstance("EC");
        g.initialize(new ECGenParameterSpec("secp256r1"));
        KeyPair kp = g.generateKeyPair();
        int short1 = 0, padded = 0, bad1 = 0;
        for (int i = 0; i < 600; i++) {
            byte[] msg = ("message " + i).getBytes("UTF-8");
            Signature s = Signature.getInstance("SHA256withECDSA");
            s.initSign(kp.getPrivate());
            s.update(msg);
            byte[] d = s.sign();
            byte[] r = SigFormat.derToRaw(d, 32);
            if (r == null || r.length != 64) { bad1++; continue; }
            if (d[3] == 31 || d[3 + d[3] + 3] < 32) short1++;
            if (d[3] == 33) padded++;
            BigInteger rr = new BigInteger(1, Arrays.copyOfRange(r, 0, 32)), ss = new BigInteger(1, Arrays.copyOfRange(r, 32, 64));
            byte[] rebuilt = der(rr.toByteArray(), ss.toByteArray());
            Signature v = Signature.getInstance("SHA256withECDSA");
            v.initVerify(kp.getPublic());
            v.update(msg);
            if (!v.verify(rebuilt)) bad1++;
        }
        check(bad1 == 0, "600 JDK signatures survive DER -> r||s -> DER and verify (" + padded + " with a padded r, " + short1 + " with a short r or s)");
        check(padded > 0 && short1 > 0, "the sample contained padded and short values");
        ECPublicKey pub = (ECPublicKey) kp.getPublic();
        check(SigFormat.fixedWidth(pub.getW().getAffineX().toByteArray(), 32).length == 32, "public X is 32 bytes");

        System.out.println(failed == 0 ? "ALL OK" : failed + " FAILED");
        if (failed != 0) System.exit(1);
    }
}
