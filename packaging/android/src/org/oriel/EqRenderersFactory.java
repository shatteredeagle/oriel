// SPDX-License-Identifier: MIT
package org.oriel;

import android.content.Context;
import androidx.media3.common.audio.AudioProcessor;
import androidx.media3.exoplayer.DefaultRenderersFactory;
import androidx.media3.exoplayer.audio.AudioSink;
import androidx.media3.exoplayer.audio.DefaultAudioSink;

/**
 * DefaultRenderersFactory with one change: the audio sink carries the EQ processor. DefaultAudioSink applies its
 * processors before the speed stage, so the EQ hears the book at its recorded speed. Audio offload is not enabled anywhere
 * in Oriel (ExoPlayer's default is off) and must stay off: offloaded audio bypasses every AudioProcessor (EqLogicTest
 * checks that no source file turns it on).
 */
final class EqRenderersFactory extends DefaultRenderersFactory {
    private final EqAudioProcessor eq;

    EqRenderersFactory(Context context, EqAudioProcessor eq) {
        super(context);
        this.eq = eq;
    }

    @Override
    @SuppressWarnings("deprecation")   // the same call DefaultRenderersFactory makes
    protected AudioSink buildAudioSink(Context context, boolean enableFloatOutput, boolean enableAudioTrackPlaybackParams) {
        return new DefaultAudioSink.Builder(context)
            .setEnableFloatOutput(enableFloatOutput)
            .setEnableAudioTrackPlaybackParams(enableAudioTrackPlaybackParams)
            .setAudioProcessors(new AudioProcessor[] {eq})
            .build();
    }
}
