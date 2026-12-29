// SPDX-License-Identifier: MIT
package org.oriel;

import androidx.media3.common.C;
import androidx.media3.common.audio.AudioProcessor;
import androidx.media3.common.audio.BaseAudioProcessor;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;

/**
 * The audiobook EQ as a Media3 AudioProcessor (docs/eq.md). Installed in DefaultAudioSink's processor list by
 * {@link EqRenderersFactory}, so it runs on the decoded PCM before ExoPlayer's speed stage and before the AudioTrack.
 * The maths live in {@link EqDsp}. 16-bit and float PCM are handled; any other encoding (24 or 32-bit integer) or an
 * unsupported channel count leaves the processor inactive and the audio unchanged. It stays active for every supported
 * format, also while the preset is Off (a copy), so a preset change never needs the sink to be reconfigured.
 */
final class EqAudioProcessor extends BaseAudioProcessor {
    private final EqDsp dsp = new EqDsp();
    private boolean floatPcm;

    /** Any thread: the next buffer fades to this spec over about 20 ms. null is Off. */
    void setSpec(EqSpec spec) { dsp.setSpec(spec); }

    @Override
    protected AudioFormat onConfigure(AudioFormat input) throws UnhandledAudioFormatException {
        boolean ok = (input.encoding == C.ENCODING_PCM_16BIT || input.encoding == C.ENCODING_PCM_FLOAT)
            && EqDsp.supports(input.sampleRate, input.channelCount);
        if (!ok) return AudioFormat.NOT_SET;   // inactive: the sink skips this processor
        floatPcm = input.encoding == C.ENCODING_PCM_FLOAT;
        dsp.configure(input.sampleRate, input.channelCount);
        return input;
    }

    @Override
    public void queueInput(ByteBuffer inputBuffer) {
        int n = inputBuffer.remaining();
        if (n == 0) return;
        ByteBuffer out = replaceOutputBuffer(n);   // native byte order, cleared
        ByteOrder was = inputBuffer.order();
        inputBuffer.order(ByteOrder.nativeOrder());   // PCM from the decoders is native-endian; read it as such
        try {
            dsp.process(inputBuffer, out, floatPcm);
        } finally {
            inputBuffer.order(was);
        }
        out.flip();
    }

    @Override
    protected void onFlush(StreamMetadata streamMetadata) { dsp.flush(); }

    @Override
    protected void onReset() { dsp.configure(0, 0); }
}
