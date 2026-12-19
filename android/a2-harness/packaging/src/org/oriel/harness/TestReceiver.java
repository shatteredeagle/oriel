// SPDX-License-Identifier: MIT
// THROWAWAY A2 harness: test hooks driven with `am broadcast -n org.oriel.a2harness/.harness.TestReceiver -a <action>`.
//   FOCUS  --ei secs N   take audio focus (speech, GAIN) for N seconds, like another app starting playback
//   FOCUS_T --ei secs N  same with GAIN_TRANSIENT (a call or a navigation prompt)
//   STATE                connect a MediaController to PlaybackService and log what a car or the system UI would see
//   SEEK --ei item I --el ms M   controller.seekTo(item, ms)
//   NEXT / PREV          controller.seekToNext/Previous
package org.oriel.harness;

import android.content.BroadcastReceiver;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.media.AudioAttributes;
import android.media.AudioFocusRequest;
import android.media.AudioManager;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import androidx.media3.common.Player;
import androidx.media3.session.MediaController;
import androidx.media3.session.SessionToken;
import com.google.common.util.concurrent.ListenableFuture;

public class TestReceiver extends BroadcastReceiver {
    private static final String TAG = "ORIELA2";
    private static AudioFocusRequest focus;

    @Override public void onReceive(final Context ctx, final Intent in) {
        final String a = in.getAction() == null ? "" : in.getAction();
        final Handler h = new Handler(Looper.getMainLooper());
        if (a.equals("FOCUS") || a.equals("FOCUS_T")) {
            final AudioManager am = ctx.getSystemService(AudioManager.class);
            int gain = a.equals("FOCUS") ? AudioManager.AUDIOFOCUS_GAIN : AudioManager.AUDIOFOCUS_GAIN_TRANSIENT;
            focus = new AudioFocusRequest.Builder(gain)
                .setAudioAttributes(new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_MEDIA).build())
                .setOnAudioFocusChangeListener(new AudioManager.OnAudioFocusChangeListener() {
                    public void onAudioFocusChange(int c) { Log.i(TAG, "test focus holder got change " + c); } }).build();
            Log.i(TAG, "test requests focus " + a + " result=" + am.requestAudioFocus(focus));
            final int secs = in.getIntExtra("secs", 5);
            h.postDelayed(new Runnable() { public void run() {
                am.abandonAudioFocusRequest(focus);
                Log.i(TAG, "test abandoned focus");
            } }, secs * 1000L);
            return;
        }
        final BroadcastReceiver.PendingResult pr = goAsync();
        SessionToken token = new SessionToken(ctx.getApplicationContext(), new ComponentName(ctx.getApplicationContext(), "org.oriel.PlaybackService"));
        final ListenableFuture<MediaController> f = new MediaController.Builder(ctx.getApplicationContext(), token).buildAsync();
        f.addListener(new Runnable() { public void run() {
            try {
                MediaController c = f.get();
                if (a.equals("STATE")) {
                    Log.i(TAG, "controller state: items=" + c.getMediaItemCount() + " index=" + c.getCurrentMediaItemIndex()
                        + " title=" + c.getMediaMetadata().title + " artist=" + c.getMediaMetadata().artist + " album=" + c.getMediaMetadata().albumTitle
                        + " duration=" + c.getDuration() + " pos=" + c.getCurrentPosition() + " playing=" + c.isPlaying()
                        + " next=" + c.isCommandAvailable(Player.COMMAND_SEEK_TO_NEXT) + " prev=" + c.isCommandAvailable(Player.COMMAND_SEEK_TO_PREVIOUS)
                        + " art=" + c.getMediaMetadata().artworkUri);
                    StringBuilder q = new StringBuilder();
                    for (int i = 0; i < c.getMediaItemCount(); i++) q.append(i).append('=').append(c.getMediaItemAt(i).mediaMetadata.title).append(' ');
                    Log.i(TAG, "controller queue: " + q);
                } else if (a.equals("SEEK")) {
                    c.seekTo(in.getIntExtra("item", 0), in.getLongExtra("ms", 0));
                } else if (a.equals("NEXT")) c.seekToNext();
                else if (a.equals("PREV")) c.seekToPrevious();
                else if (a.equals("PLAY")) c.play();
                else if (a.equals("PAUSE")) c.pause();
                c.release();
            } catch (Exception e) { Log.e(TAG, "controller failed: " + e); }
            pr.finish();
        } }, new java.util.concurrent.Executor() { public void execute(Runnable r) { new Handler(Looper.getMainLooper()).post(r); } });
    }
}
