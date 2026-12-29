// SPDX-License-Identifier: MIT
// Desktop test of the audiobook EQ maths (EqSpec, EqDsp): wire parsing, frequency response against the RBJ reference
// values, 16-bit and float PCM, mono and stereo, flush, sample-rate change, click-free live switching, and a source lint
// that audio offload is never enabled (it would bypass the processor). EqAudioProcessor and EqRenderersFactory need
// Media3 and are only compiled by the Gradle build. Run: packaging/android/test/run.sh
package org.oriel;

import java.io.File;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.file.Files;

public class EqDspTest {
    static int failures;
    static void check(boolean ok, String what) { if (!ok) { failures++; System.err.println("FAIL: " + what); } }
    static void near(double got, double want, double tol, String what) {
        check(Math.abs(got - want) <= tol, what + ": got " + got + ", want " + want + " +-" + tol);
    }

    static EqSpec spec(String wire) {
        EqSpec s = EqSpec.parse(wire);
        if (s == null) throw new IllegalStateException("bad spec " + wire);
        return s;
    }

    // ---- helpers ----------------------------------------------------------------------------

    /** Interleaved sine, same tone on every channel with amplitude amp (0..1), as 16-bit LE. */
    static ByteBuffer sine16(double f, double fs, int frames, int ch, double amp) {
        ByteBuffer b = ByteBuffer.allocate(frames * ch * 2).order(ByteOrder.LITTLE_ENDIAN);
        for (int i = 0; i < frames; i++) {
            short v = (short) Math.round(amp * 32767 * Math.sin(2 * Math.PI * f * i / fs));
            for (int c = 0; c < ch; c++) b.putShort(v);
        }
        b.flip();
        return b;
    }

    static ByteBuffer sineFloat(double f, double fs, int frames, int ch, double amp) {
        ByteBuffer b = ByteBuffer.allocate(frames * ch * 4).order(ByteOrder.LITTLE_ENDIAN);
        for (int i = 0; i < frames; i++) {
            float v = (float) (amp * Math.sin(2 * Math.PI * f * i / fs));
            for (int c = 0; c < ch; c++) b.putFloat(v);
        }
        b.flip();
        return b;
    }

    static ByteBuffer run(EqDsp d, ByteBuffer in, boolean floatPcm) {
        ByteBuffer out = ByteBuffer.allocate(in.remaining()).order(ByteOrder.LITTLE_ENDIAN);
        d.process(in, out, floatPcm);
        out.flip();
        return out;
    }

    /** Samples of channel ch (16-bit), as fractions of full scale. */
    static double[] read16(ByteBuffer b, int ch, int channels) {
        int n = b.remaining() / (2 * channels);
        double[] r = new double[n];
        for (int i = 0; i < n; i++) r[i] = b.getShort(i * channels * 2 + ch * 2) / 32768.0;
        return r;
    }

    /** Gain in dB of a steady sine through the dsp: rms of the second half over the rms of the input times sqrt 2. */
    static double gainDb(EqSpec s, double f, double fs, boolean floatPcm) {
        EqDsp d = new EqDsp();
        d.setSpec(s);
        d.configure((int) fs, 1);
        int frames = (int) (fs * 2);
        double amp = 0.1;   // headroom: the 16-bit path must not clip while measuring
        ByteBuffer out = run(d, floatPcm ? sineFloat(f, fs, frames, 1, amp) : sine16(f, fs, frames, 1, amp), floatPcm);
        double sum = 0; int cnt = 0;
        for (int i = frames / 2; i < frames; i++) {
            double y = floatPcm ? out.getFloat(i * 4) : out.getShort(i * 2) / 32768.0;
            sum += y * y; cnt++;
        }
        return 20 * Math.log10(Math.sqrt(2 * sum / cnt) / amp);
    }

    // ---- tests ------------------------------------------------------------------------------

    static void parsing() {
        EqSpec car = spec("1|-3|hp,110,0,0.707|pk,2800,2.5,0.8|pk,5000,1,1");   // exactly what abp::eq::toWire gives for Car
        check(car.size() == 3 && car.preGainDb == -3, "car: three filters, pre-gain -3");
        check(car.type[0] == EqSpec.HIGH_PASS && car.type[1] == EqSpec.PEAKING, "car filter types");
        near(car.freqHz[1], 2800, 0, "car peak freq");
        near(car.gainDb[1], 2.5, 0, "car peak gain");
        check(spec("1|0").isIdentity() && EqSpec.OFF.isIdentity(), "Off is the identity");
        check(!spec("1|-3").isIdentity(), "a pre-gain alone is not the identity");
        check(spec("1|0|ls,180,2.5,0.707|hs,5500,-2,0.707").type[0] == EqSpec.LOW_SHELF, "shelves parse");
        String[] bad = {null, "", "2|0", "1", "1|abc", "1|0|xx,100,0,1", "1|0|pk,100,0", "1|0|pk,-5,0,1", "1|0|pk,100,NaN,1",
                        "1|0|pk,100,Infinity,1", "1|0|pk,0,0,1"};
        for (String b : bad) check(EqSpec.parse(b) == null, "rejected: " + b);
        StringBuilder many = new StringBuilder("1|0");
        for (int i = 0; i < 13; i++) many.append("|pk,100,0,1");
        check(EqSpec.parse(many.toString()) == null, "more than 12 filters rejected");
        near(spec("1|0|pk,100,99,1").gainDb[0], 12, 0, "absurd gain clamped");
    }

    static void identityIsBitExact() {
        for (boolean fl : new boolean[] {false, true}) {
            EqDsp d = new EqDsp();
            d.configure(44100, 2);
            ByteBuffer in = fl ? sineFloat(440, 44100, 1000, 2, 0.7) : sine16(440, 44100, 1000, 2, 0.7);
            ByteBuffer copy = in.duplicate().order(ByteOrder.LITTLE_ENDIAN);
            check(d.isIdentity(), "Off is an identity");
            ByteBuffer out = run(d, in, fl);
            check(out.equals(copy), "Off passes the audio untouched (" + (fl ? "float" : "16-bit") + ")");
        }
    }

    static void frequencyResponse() {
        double[] rates = {44100, 48000};
        for (double fs : rates) {
            // Peaking: exactly its gain at the centre, flat far away. High-pass: -3.01 dB at the corner (Butterworth).
            near(gainDb(spec("1|0|pk,1000,3,1"), 1000, fs, false), 3.0, 0.1, "peak +3 dB at 1 kHz " + fs);
            near(gainDb(spec("1|0|pk,1000,3,1"), 100, fs, false), 0.0, 0.2, "peak flat at 100 Hz " + fs);
            near(gainDb(spec("1|0|pk,300,-4,0.7"), 300, fs, true), -4.0, 0.1, "peak -4 dB at 300 Hz (float) " + fs);
            near(gainDb(spec("1|0|hp,100,0,0.70710678"), 100, fs, false), -3.01, 0.1, "high-pass corner " + fs);
            near(gainDb(spec("1|0|hp,100,0,0.70710678"), 50, fs, false), -12.3, 0.2, "high-pass one octave below " + fs);
            near(gainDb(spec("1|0|hp,100,0,0.70710678"), 2000, fs, false), 0.0, 0.1, "high-pass passband " + fs);
            near(gainDb(spec("1|0|ls,180,2.5,0.707"), 40, fs, false), 2.5, 0.15, "low shelf far end " + fs);
            near(gainDb(spec("1|0|hs,5500,-2,0.707"), 15000, fs, false), -2.0, 0.2, "high shelf far end " + fs);
            near(gainDb(spec("1|-6"), 1000, fs, false), -6.0206, 0.05, "pre-gain alone " + fs);
            // The whole Car preset, pre-gain included (values from the C++ test's reference at the same spots).
            EqSpec car = spec("1|-3|hp,110,0,0.707|pk,2800,2.5,0.8|pk,5000,1,1");
            check(gainDb(car, 50, fs, false) < gainDb(car, 1000, fs, false) - 12, "car: rumble well down " + fs);
            check(gainDb(car, 2800, fs, false) > gainDb(car, 1000, fs, false) + 2, "car: speech lift " + fs);
            check(gainDb(car, 2800, fs, false) <= 0.1, "car: no gain above full scale " + fs);
        }
    }

    static void sixteenBitAndFloatAgree() {
        EqSpec s = spec("1|-3|hp,110,0,0.707|pk,2800,2.5,0.8");
        double a = gainDb(s, 2800, 48000, false), b = gainDb(s, 2800, 48000, true);
        near(a, b, 0.02, "16-bit and float give the same response");
    }

    static void stereoChannelsAreIndependent() {
        EqDsp d = new EqDsp();
        d.setSpec(spec("1|-2|hp,100,0,0.707|pk,3000,3,1"));
        d.configure(48000, 2);
        int frames = 4800;
        ByteBuffer in = ByteBuffer.allocate(frames * 4).order(ByteOrder.LITTLE_ENDIAN);
        for (int i = 0; i < frames; i++) {
            in.putShort((short) Math.round(0.5 * 32767 * Math.sin(2 * Math.PI * 1000 * i / 48000.0)));   // left: tone
            in.putShort((short) 0);                                                                  // right: silence
        }
        in.flip();
        ByteBuffer out = run(d, in, false);
        double[] l = read16(out, 0, 2), r = read16(out, 1, 2);
        double peakL = 0, peakR = 0;
        for (int i = 0; i < frames; i++) { peakL = Math.max(peakL, Math.abs(l[i])); peakR = Math.max(peakR, Math.abs(r[i])); }
        check(peakL > 0.2, "left carries the tone");
        check(peakR == 0, "right stays silent (no crosstalk), peak " + peakR);
    }

    static void monoWorks() {
        near(gainDb(spec("1|0|pk,1000,3,1"), 1000, 48000, false), 3.0, 0.1, "mono");
    }

    static void sixteenBitClipsInsteadOfWrapping() {
        EqDsp d = new EqDsp();
        d.setSpec(spec("1|6|pk,1000,12,1"));   // deliberately hot: pre-gain +6, boost +12
        d.configure(48000, 1);
        ByteBuffer out = run(d, sine16(1000, 48000, 4800, 1, 1.0), false);
        double[] y = read16(out, 0, 1);
        double peak = 0, min = 0;
        for (double v : y) { peak = Math.max(peak, v); min = Math.min(min, v); }
        check(peak > 0.99 && min < -0.99, "the hot signal saturates");
        // A wrap would flip the sign near the peaks. The peaking filter has no phase shift at its centre frequency, so
        // wherever the input is clearly positive the output must be positive too (and the other way round).
        int wrong = 0;
        for (int i = 2400; i < y.length; i++) {
            double x = Math.sin(2 * Math.PI * 1000 * i / 48000.0);
            if ((x > 0.3 && y[i] <= 0) || (x < -0.3 && y[i] >= 0)) wrong++;
        }
        check(wrong == 0, "no wrap-around: " + wrong + " samples with the wrong sign");
    }

    static void flushClearsTheFilterMemory() {
        EqDsp d = new EqDsp();
        d.setSpec(spec("1|0|hp,100,0,0.707|pk,300,-4,0.7"));
        d.configure(48000, 1);
        run(d, sine16(200, 48000, 4800, 1, 0.9), false);   // fill the memory with signal
        d.flush();
        ByteBuffer out = run(d, ByteBuffer.allocate(2 * 480).order(ByteOrder.LITTLE_ENDIAN), false);
        boolean silent = true;
        for (int i = 0; i < 480; i++) if (out.getShort(i * 2) != 0) silent = false;
        check(silent, "silence after a flush stays silent (nothing rings on from before the seek)");
    }

    static void sampleRateChangeRebuildsTheFilters() {
        EqDsp d = new EqDsp();
        EqSpec s = spec("1|0|hp,100,0,0.70710678");
        d.setSpec(s);
        for (int fs : new int[] {48000, 22050, 44100}) {
            d.configure(fs, 1);   // as the processor does when the stream format changes
            int frames = fs * 2;
            ByteBuffer out = run(d, sine16(100, fs, frames, 1, 0.1), false);
            double sum = 0; int cnt = 0;
            for (int i = frames / 2; i < frames; i++) { double y = out.getShort(i * 2) / 32768.0; sum += y * y; cnt++; }
            near(20 * Math.log10(Math.sqrt(2 * sum / cnt) / 0.1), -3.01, 0.1, "corner stays at 100 Hz after a change to " + fs + " Hz");
        }
        check(EqDsp.supports(44100, 2) && !EqDsp.supports(44100, 9) && !EqDsp.supports(0, 2), "supported formats");
    }

    static void chunkSizeDoesNotMatter() {
        EqSpec s = spec("1|-3|hp,110,0,0.707|pk,2800,2.5,0.8");
        EqDsp whole = new EqDsp(), parts = new EqDsp();
        whole.setSpec(s); parts.setSpec(s);
        whole.configure(48000, 2); parts.configure(48000, 2);
        ByteBuffer in = sine16(700, 48000, 3001, 2, 0.6);
        ByteBuffer ref = run(whole, in.duplicate().order(ByteOrder.LITTLE_ENDIAN), false);
        ByteBuffer got = ByteBuffer.allocate(in.remaining()).order(ByteOrder.LITTLE_ENDIAN);
        int[] sizes = {1, 7, 100, 513, 2380};
        int k = 0;
        while (in.hasRemaining()) {
            int n = Math.min(sizes[k++ % sizes.length] * 4, in.remaining());
            ByteBuffer piece = in.slice().order(ByteOrder.LITTLE_ENDIAN);
            piece.limit(n);
            in.position(in.position() + n);
            parts.process(piece, got, false);
        }
        got.flip();
        check(got.equals(ref), "the same audio in any chunking gives the same output");
    }

    /** A preset change mid-stream ramps: no step larger than the signal itself makes, and it ends on the new response. */
    static void liveSwitchHasNoClick() {
        double fs = 48000;
        EqDsp d = new EqDsp();
        d.configure((int) fs, 1);   // Off
        int half = 4800;
        ByteBuffer first = run(d, sine16(200, fs, half, 1, 0.5), false);
        d.setSpec(spec("1|-6"));   // a drastic change on purpose: half the level. A hard switch would jump by about 0.25.
        // The second buffer continues the same sine.
        ByteBuffer in = ByteBuffer.allocate(half * 2).order(ByteOrder.LITTLE_ENDIAN);
        for (int i = half; i < 2 * half; i++) in.putShort((short) Math.round(0.5 * 32767 * Math.sin(2 * Math.PI * 200 * i / fs)));
        in.flip();
        ByteBuffer second = run(d, in, false);
        double[] y = new double[2 * half];
        double[] a = read16(first, 0, 1), b = read16(second, 0, 1);
        System.arraycopy(a, 0, y, 0, half);
        System.arraycopy(b, 0, y, half, half);
        double maxStep = 0;
        for (int i = 1; i < y.length; i++) maxStep = Math.max(maxStep, Math.abs(y[i] - y[i - 1]));
        check(maxStep < 0.03, "no click at the switch (max sample step " + maxStep + ", the tone's own is 0.013)");
        double lateSum = 0;
        for (int i = y.length - 1000; i < y.length; i++) lateSum += y[i] * y[i];
        near(20 * Math.log10(Math.sqrt(2 * lateSum / 1000) / 0.5), -6.02, 0.2, "settled on the new spec");
        // The ramp takes about 20 ms: 960 frames at 48 kHz. Right after it, the level is already the new one.
        double midSum = 0;
        for (int i = half + 1200; i < half + 1200 + 480; i++) midSum += y[i] * y[i];
        near(20 * Math.log10(Math.sqrt(2 * midSum / 480) / 0.5), -6.02, 0.5, "the ramp is over within about 25 ms");
        check(d.isIdentity() == false, "still processing the new spec");
    }

    static void switchingToOffAndBackIsStable() {
        EqDsp d = new EqDsp();
        d.configure(44100, 2);
        EqSpec[] seq = {spec("1|-3|hp,110,0,0.707|pk,2800,2.5,0.8"), EqSpec.OFF, spec("1|-3|hp,90,0,0.707|pk,3000,2.5,0.8|hs,5500,1.5,0.707"), EqSpec.OFF};
        double worst = 0;
        for (int round = 0; round < 8; round++) {
            d.setSpec(seq[round % seq.length]);
            ByteBuffer out = run(d, sine16(900, 44100, 2205, 2, 0.4), false);
            for (double v : read16(out, 0, 2)) worst = Math.max(worst, Math.abs(v));
        }
        check(worst < 0.6, "no blow-up while switching (peak " + worst + ")");
    }

    /** Offload would route the PCM around every AudioProcessor: no source file may turn it on. */
    static void offloadIsNeverEnabled(File srcRoot) throws Exception {
        int seen = 0;
        File[] files = srcRoot.listFiles();
        check(files != null, "source dir readable");
        for (File f : files) {
            if (!f.getName().endsWith(".java")) continue;
            String t = new String(Files.readAllBytes(f.toPath()), "UTF-8").replaceAll("//.*", "");
            seen++;
            check(!t.contains("setAudioOffloadPreferences"), f.getName() + " must not configure audio offload");
            check(!t.contains("AUDIO_OFFLOAD_MODE_ENABLED") && !t.contains("AUDIO_OFFLOAD_MODE_REQUIRED"), f.getName() + " must not enable offload");
            check(!t.contains("experimentalSetOffloadSchedulingEnabled"), f.getName() + " must not enable offload scheduling");
        }
        check(seen > 5, "the lint saw the source files");
        String bridge = new String(Files.readAllBytes(new File(srcRoot, "PlayerBridge.java").toPath()), "UTF-8");
        check(bridge.contains("new EqRenderersFactory(ctx, eq)"), "PlayerBridge builds its player with the EQ renderers factory");
        check(bridge.contains("eq.setSpec(eqSpec)"), "a new player starts with the remembered EQ");
    }

    public static void main(String[] a) throws Exception {
        parsing();
        identityIsBitExact();
        frequencyResponse();
        sixteenBitAndFloatAgree();
        stereoChannelsAreIndependent();
        monoWorks();
        sixteenBitClipsInsteadOfWrapping();
        flushClearsTheFilterMemory();
        sampleRateChangeRebuildsTheFilters();
        chunkSizeDoesNotMatter();
        liveSwitchHasNoClick();
        switchingToOffAndBackIsStable();
        offloadIsNeverEnabled(new File(a[0]));
        if (failures > 0) { System.err.println(failures + " failure(s)"); System.exit(1); }
        System.out.println("EqDspTest ok");
    }
}
