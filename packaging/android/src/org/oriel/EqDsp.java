// SPDX-License-Identifier: MIT
package org.oriel;

import java.nio.ByteBuffer;

/**
 * The audio maths of the audiobook EQ: a cascade of RBJ biquads (the same formulas as src/audio/eq/eqprofile.cpp) over
 * interleaved 16-bit or float PCM, any channel count. No Android or Media3 types, so it runs on a desktop JDK (EqDspTest);
 * {@link EqAudioProcessor} is the thin Media3 wrapper.
 *
 * Live changes: {@link #setSpec} may be called from any thread. The next buffer starts a crossfade (RAMP_SECONDS) from the
 * cascade that is playing to a fresh cascade of the new spec, so a preset change makes no click and the player is never
 * rebuilt. {@link #configure} (sample rate or channel count changed) and {@link #flush} (seek, new stream) rebuild at once
 * and clear the filter memory.
 */
final class EqDsp {
    static final double RAMP_SECONDS = 0.020;
    static final int MAX_CHANNELS = 8;
    private static final double PI = Math.PI;

    /** One compiled spec: coefficients per stage and the filter memory per stage and channel. */
    private static final class Cascade {
        final EqSpec spec;
        final double gain;
        final int stages, channels;
        final double[] b0, b1, b2, a1, a2;
        final double[] z1, z2;

        Cascade(EqSpec spec, int sampleRate, int channels) {
            this.spec = spec;
            this.channels = channels;
            gain = Math.pow(10, spec.preGainDb / 20);
            stages = spec.size();
            b0 = new double[stages]; b1 = new double[stages]; b2 = new double[stages]; a1 = new double[stages]; a2 = new double[stages];
            for (int i = 0; i < stages; i++) design(spec.type[i], spec.freqHz[i], spec.gainDb[i], spec.q[i], sampleRate, i);
            z1 = new double[stages * channels];
            z2 = new double[stages * channels];
        }

        private void design(int type, double f, double gainDb, double q, double fs, int i) {
            f = Math.max(1, Math.min(f, 0.45 * fs));
            q = Math.max(0.1, Math.min(q, 20));
            double w0 = 2 * PI * f / fs, cw = Math.cos(w0), sw = Math.sin(w0), alpha = sw / (2 * q);
            double A = Math.pow(10, gainDb / 40);
            double nb0, nb1, nb2, na0, na1, na2;
            switch (type) {
                case EqSpec.HIGH_PASS:
                    nb0 = (1 + cw) / 2; nb1 = -(1 + cw); nb2 = (1 + cw) / 2;
                    na0 = 1 + alpha; na1 = -2 * cw; na2 = 1 - alpha;
                    break;
                case EqSpec.PEAKING:
                    nb0 = 1 + alpha * A; nb1 = -2 * cw; nb2 = 1 - alpha * A;
                    na0 = 1 + alpha / A; na1 = -2 * cw; na2 = 1 - alpha / A;
                    break;
                case EqSpec.LOW_SHELF: {
                    double t = 2 * Math.sqrt(A) * alpha;
                    nb0 = A * ((A + 1) - (A - 1) * cw + t);
                    nb1 = 2 * A * ((A - 1) - (A + 1) * cw);
                    nb2 = A * ((A + 1) - (A - 1) * cw - t);
                    na0 = (A + 1) + (A - 1) * cw + t;
                    na1 = -2 * ((A - 1) + (A + 1) * cw);
                    na2 = (A + 1) + (A - 1) * cw - t;
                    break;
                }
                default: {   // HIGH_SHELF
                    double t = 2 * Math.sqrt(A) * alpha;
                    nb0 = A * ((A + 1) + (A - 1) * cw + t);
                    nb1 = -2 * A * ((A - 1) + (A + 1) * cw);
                    nb2 = A * ((A + 1) + (A - 1) * cw - t);
                    na0 = (A + 1) - (A - 1) * cw + t;
                    na1 = 2 * ((A - 1) - (A + 1) * cw);
                    na2 = (A + 1) - (A - 1) * cw - t;
                    break;
                }
            }
            b0[i] = nb0 / na0; b1[i] = nb1 / na0; b2[i] = nb2 / na0; a1[i] = na1 / na0; a2[i] = na2 / na0;
        }

        /** One sample of one channel through the whole cascade (transposed direct form II). */
        double tick(int ch, double x) {
            x *= gain;
            for (int s = 0; s < stages; s++) {
                int k = s * channels + ch;
                double y = b0[s] * x + z1[k];
                z1[k] = b1[s] * x - a1[s] * y + z2[k];
                z2[k] = b2[s] * x - a2[s] * y;
                x = y;
            }
            return x;
        }
    }

    private volatile EqSpec target = EqSpec.OFF;
    private int sampleRate, channels;           // 0: not configured
    private Cascade active, fading;
    private int fadeLeft, fadeTotal;

    /** Any thread. Takes effect from the next buffer, with a crossfade. null means Off. */
    void setSpec(EqSpec spec) { target = spec == null ? EqSpec.OFF : spec; }

    EqSpec target() { return target; }

    /** False when this format cannot be processed (the processor then stays inactive and the audio passes untouched). */
    static boolean supports(int sampleRate, int channels) { return sampleRate >= 8000 && channels >= 1 && channels <= MAX_CHANNELS; }

    /** A new stream format: rebuild for it and clear the memory. */
    void configure(int sampleRate, int channels) {
        this.sampleRate = sampleRate;
        this.channels = channels;
        flush();
    }

    /** Seek or new stream: no old audio follows, so no crossfade and no filter memory. */
    void flush() {
        fading = null;
        fadeLeft = 0;
        active = sampleRate > 0 ? new Cascade(target, sampleRate, channels) : null;
    }

    /** True when the audio would pass unchanged (nothing active, nothing pending, no fade). */
    boolean isIdentity() {
        return fading == null && (active == null || active.spec.isIdentity()) && target.isIdentity();
    }

    /**
     * Filters the frames of {@code in} (all of its remaining bytes, whole frames) into {@code out}, which needs the same
     * number of bytes free; both advance. Float input stays float, 16-bit stays 16-bit (rounded and clipped).
     */
    void process(ByteBuffer in, ByteBuffer out, boolean floatPcm) {
        if (active == null) { out.put(in); return; }
        if (fading == null && active.spec != target) {
            fading = new Cascade(target, sampleRate, channels);
            fadeTotal = fadeLeft = Math.max(1, (int) (RAMP_SECONDS * sampleRate));
        }
        if (fading == null && active.spec.isIdentity()) { out.put(in); return; }
        final int bytes = floatPcm ? 4 : 2;
        final int frames = in.remaining() / (bytes * channels);
        final boolean fade = fading != null;
        for (int n = 0; n < frames; n++) {
            double w = 1;
            if (fade) w = 1 - (double) fadeLeft / fadeTotal;   // 0 .. 1 over the ramp, 1 once it is over
            for (int ch = 0; ch < channels; ch++) {
                double x = floatPcm ? in.getFloat() : in.getShort() / 32768.0;
                double y;
                if (fade && fadeLeft > 0) y = (1 - w) * active.tick(ch, x) + w * fading.tick(ch, x);
                else if (fade) y = fading.tick(ch, x);
                else y = active.tick(ch, x);
                if (floatPcm) out.putFloat((float) y);
                else {
                    long v = Math.round(y * 32768.0);
                    out.putShort((short) (v > 32767 ? 32767 : v < -32768 ? -32768 : v));
                }
            }
            if (fade && fadeLeft > 0) fadeLeft--;
        }
        if (fade && fadeLeft == 0) { active = fading; fading = null; }
        // A trailing partial frame (never sent by ExoPlayer) is passed through rather than dropped.
        if (in.hasRemaining()) out.put(in);
    }
}
