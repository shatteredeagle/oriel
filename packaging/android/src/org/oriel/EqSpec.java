// SPDX-License-Identifier: MIT
package org.oriel;

/**
 * An audiobook EQ profile as the core hands it over: a pre-gain and an ordered list of biquad filters. Parsed from the
 * wire form of abp::eq::toWire (src/audio/eq/eqprofile.h): {@code 1|<preGainDb>|<type>,<freqHz>,<gainDb>,<q>|...} with
 * type hp, ls, hs or pk. Immutable, pure Java (runs on a desktop JDK for the tests).
 */
final class EqSpec {
    static final int HIGH_PASS = 0, LOW_SHELF = 1, HIGH_SHELF = 2, PEAKING = 3;
    static final int MAX_FILTERS = 12;
    /** No processing at all. */
    static final EqSpec OFF = new EqSpec(0, new int[0], new double[0], new double[0], new double[0]);

    final double preGainDb;
    final int[] type;
    final double[] freqHz, gainDb, q;

    EqSpec(double preGainDb, int[] type, double[] freqHz, double[] gainDb, double[] q) {
        this.preGainDb = preGainDb; this.type = type; this.freqHz = freqHz; this.gainDb = gainDb; this.q = q;
    }

    int size() { return type.length; }

    /** True when the spec changes nothing (no filters, no gain). */
    boolean isIdentity() { return type.length == 0 && preGainDb == 0; }

    /** Parses the wire form; null when it is malformed (the caller keeps what it had). Gains are clamped to a sane range. */
    static EqSpec parse(String wire) {
        if (wire == null) return null;
        String[] parts = wire.split("\\|", -1);
        if (parts.length < 2 || parts.length - 2 > MAX_FILTERS || !parts[0].equals("1")) return null;
        try {
            double pre = finite(Double.parseDouble(parts[1]));
            int n = parts.length - 2;
            int[] t = new int[n];
            double[] f = new double[n], g = new double[n], q = new double[n];
            for (int i = 0; i < n; i++) {
                String[] x = parts[i + 2].split(",", -1);
                if (x.length != 4) return null;
                t[i] = typeOf(x[0]);
                if (t[i] < 0) return null;
                f[i] = finite(Double.parseDouble(x[1]));
                g[i] = Math.max(-24, Math.min(12, finite(Double.parseDouble(x[2]))));
                q[i] = finite(Double.parseDouble(x[3]));
                if (!(f[i] > 0)) return null;
            }
            return new EqSpec(Math.max(-24, Math.min(6, pre)), t, f, g, q);
        } catch (NumberFormatException e) {
            return null;
        }
    }

    private static double finite(double v) {
        if (Double.isNaN(v) || Double.isInfinite(v)) throw new NumberFormatException("not finite");
        return v;
    }

    private static int typeOf(String s) {
        if (s.equals("hp")) return HIGH_PASS;
        if (s.equals("ls")) return LOW_SHELF;
        if (s.equals("hs")) return HIGH_SHELF;
        if (s.equals("pk")) return PEAKING;
        return -1;
    }
}
