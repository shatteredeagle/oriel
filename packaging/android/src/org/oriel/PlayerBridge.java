// SPDX-License-Identifier: MIT
package org.oriel;

import android.content.Context;
import android.content.Intent;
import android.net.Uri;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import androidx.media3.common.AudioAttributes;
import androidx.media3.common.C;
import androidx.media3.common.MediaItem;
import androidx.media3.common.PlaybackException;
import androidx.media3.common.PlaybackParameters;
import androidx.media3.common.Player;
import androidx.media3.datasource.DefaultDataSource;
import androidx.media3.datasource.DefaultHttpDataSource;
import androidx.media3.exoplayer.ExoPlayer;
import androidx.media3.exoplayer.source.DefaultMediaSourceFactory;
import java.util.ArrayList;
import java.util.Collections;
import java.util.List;

/**
 * ExoPlayer for the book's files (design 5.2). Used from the Android main thread only: the static
 * entry points below are what C++ (Media3AudioOutput) calls, from any thread, and each one posts to
 * the main looper. A command that arrives before the service exists is queued and the service is
 * started; PlaybackService.onCreate() then creates the bridge and drains the queue.
 */
public final class PlayerBridge {
    private static final String TAG = "OrielPlayer";
    private static final Handler MAIN = new Handler(Looper.getMainLooper());
    private static final List<Cmd> pending = new ArrayList<>();   // main thread only
    private static PlayerBridge instance;                        // main thread only
    private static Context appContext;
    private static boolean startRequested;
    private static boolean uiVisible;

    private interface Cmd { void run(PlayerBridge b); }

    private final ExoPlayer player;
    private final DefaultHttpDataSource.Factory http;
    private boolean lastBuffering;
    private final Runnable reporter = new Runnable() {
        @Override public void run() {
            if (player.getPlayWhenReady()) reportPosition();
            MAIN.postDelayed(this, uiVisible ? 250 : 1000);
        }
    };

    // ---- static API for C++ (any thread) ----------------------------------------------------

    /** Gives the bridge a Context to start the playback service with. */
    public static void attach(Context ctx) { appContext = ctx.getApplicationContext(); }

    public static void setSource(final String url, final long startMs) { post(new Cmd() { public void run(PlayerBridge b) { b.doSetSource(url, startMs); } }); }
    public static void preload(final String url) { post(new Cmd() { public void run(PlayerBridge b) { b.doPreload(url); } }); }
    public static void play() { post(new Cmd() { public void run(PlayerBridge b) { b.doPlay(); } }); }
    public static void pause() { post(new Cmd() { public void run(PlayerBridge b) { b.player.setPlayWhenReady(false); } }); }
    public static void seek(final long ms) { post(new Cmd() { public void run(PlayerBridge b) { b.player.seekTo(Math.max(0, ms)); b.reportPosition(); } }); }
    public static void setRate(final float rate) { post(new Cmd() { public void run(PlayerBridge b) { b.player.setPlaybackParameters(new PlaybackParameters(rate, 1f)); } }); }
    public static void setVolume(final float v) { post(new Cmd() { public void run(PlayerBridge b) { b.applyUserVolume(v); } }); }
    public static void setMuted(final boolean m) { post(new Cmd() { public void run(PlayerBridge b) { b.applyMuted(m); } }); }
    public static void stop() { post(new Cmd() { public void run(PlayerBridge b) { b.player.stop(); b.player.clearMediaItems(); } }); }

    /** 250 ms position reports while a UI client is visible, 1 s otherwise. */
    public static void setUiVisible(final boolean visible) { MAIN.post(new Runnable() { public void run() { uiVisible = visible; } }); }

    // ---- service side ------------------------------------------------------------------------

    /** Main thread. Called by PlaybackService.onCreate(). */
    static PlayerBridge create(Context ctx) {
        if (instance != null) return instance;
        instance = new PlayerBridge(ctx);
        List<Cmd> todo = new ArrayList<>(pending);
        pending.clear();
        for (Cmd c : todo) c.run(instance);
        return instance;
    }

    /** Main thread. Called by PlaybackService.onDestroy(). */
    static void destroy() {
        startRequested = false;
        if (instance != null) { instance.release(); instance = null; }
    }

    static PlayerBridge get() { return instance; }

    ExoPlayer exo() { return player; }

    private static void post(final Cmd c) {
        MAIN.post(new Runnable() {
            @Override public void run() {
                if (instance != null) { c.run(instance); return; }
                pending.add(c);
                ensureService();
            }
        });
    }

    private static void ensureService() {
        if (startRequested || appContext == null) return;
        startRequested = true;
        try {
            appContext.startForegroundService(new Intent(appContext, PlaybackService.class));
        } catch (RuntimeException e) {
            startRequested = false;
            Log.e(TAG, "cannot start the playback service: " + e);
        }
    }

    private PlayerBridge(Context ctx) {
        http = new DefaultHttpDataSource.Factory()
            .setUserAgent("Oriel")
            .setAllowCrossProtocolRedirects(true);
        player = new ExoPlayer.Builder(ctx)
            .setMediaSourceFactory(new DefaultMediaSourceFactory(new DefaultDataSource.Factory(ctx, http)))
            .setAudioAttributes(new AudioAttributes.Builder()
                .setUsage(C.USAGE_MEDIA).setContentType(C.AUDIO_CONTENT_TYPE_SPEECH).build(), true)
            .setHandleAudioBecomingNoisy(true)
            .setWakeMode(C.WAKE_MODE_NETWORK)
            .build();
        player.addListener(new Player.Listener() {
            @Override public void onPlaybackStateChanged(int state) {
                updateBuffering();
                if (state == Player.STATE_READY) reportPosition();
                if (state == Player.STATE_ENDED) NativeBridge.finished();
            }
            @Override public void onPlaybackSuppressionReasonChanged(int reason) { updateBuffering(); }
            @Override public void onMediaItemTransition(MediaItem item, int reason) {
                // The preloaded next file took over without a gap: the controller then calls setSource() with
                // that file, which adopts it (see doSetSource).
                if (reason == Player.MEDIA_ITEM_TRANSITION_REASON_AUTO) NativeBridge.finished();
            }
            @Override public void onPlayWhenReadyChanged(boolean playWhenReady, int reason) {
                if (playWhenReady) return;
                if (reason == Player.PLAY_WHEN_READY_CHANGE_REASON_AUDIO_FOCUS_LOSS)
                    NativeBridge.systemPause(NativeBridge.PAUSE_FOCUS_LOSS);
                else if (reason == Player.PLAY_WHEN_READY_CHANGE_REASON_AUDIO_BECOMING_NOISY)
                    NativeBridge.systemPause(NativeBridge.PAUSE_BECOMING_NOISY);
                else if (reason != Player.PLAY_WHEN_READY_CHANGE_REASON_USER_REQUEST)
                    NativeBridge.systemPause(NativeBridge.PAUSE_OTHER);
            }
            @Override public void onPlayerError(PlaybackException e) {
                Log.e(TAG, "player error " + e.getErrorCodeName());
                NativeBridge.error(e.getErrorCodeName() + ": " + String.valueOf(e.getMessage())
                    + (e.getCause() != null ? " (" + e.getCause().getClass().getSimpleName() + ": " + e.getCause().getMessage() + ")" : ""));
                NativeBridge.buffering(false);
            }
        });
        MAIN.postDelayed(reporter, 1000);
        Log.i(TAG, "bridge created");
    }

    private void release() {
        MAIN.removeCallbacks(reporter);
        player.release();
    }

    private void updateBuffering() {
        boolean b = player.getPlaybackState() == Player.STATE_BUFFERING
            || (player.getPlayWhenReady() && player.getPlaybackSuppressionReason() != Player.PLAYBACK_SUPPRESSION_REASON_NONE);
        if (b != lastBuffering) { lastBuffering = b; NativeBridge.buffering(b); }
    }

    private void reportPosition() {
        int s = player.getPlaybackState();
        if (s == Player.STATE_READY || s == Player.STATE_BUFFERING) NativeBridge.position(player.getCurrentPosition());
    }

    private float userVolume = 1f;
    private boolean muted;
    private void applyUserVolume(float v) { userVolume = Math.max(0f, Math.min(1f, v)); applyVolume(); }
    private void applyMuted(boolean m) { muted = m; applyVolume(); }
    private void applyVolume() { player.setVolume(muted ? 0f : userVolume); }

    // The token travels in a header; the item's id and uri never contain it.
    private MediaItem item(String url) {
        String[] parts = UrlAuth.split(url);
        if (parts[1] != null)
            http.setDefaultRequestProperties(Collections.singletonMap("Authorization", "Bearer " + parts[1]));
        return new MediaItem.Builder().setMediaId(parts[0]).setUri(Uri.parse(parts[0])).build();
    }

    private int indexOf(String id) {
        for (int i = 0; i < player.getMediaItemCount(); i++)
            if (id.equals(player.getMediaItemAt(i).mediaId)) return i;
        return -1;
    }

    private void doSetSource(String url, long startMs) {
        MediaItem it = item(url);
        int idx = indexOf(it.mediaId);
        if (idx >= 0 && player.getPlaybackState() != Player.STATE_IDLE) {
            // Already queued (preloaded) or already current: switch without a gap.
            if (idx != player.getCurrentMediaItemIndex()) {
                player.seekTo(idx, Math.max(0, startMs));
                player.setPlayWhenReady(false);   // the caller starts playback with play(), like a fresh source
            } else if (Math.abs(player.getCurrentPosition() - startMs) > 2000) {
                player.seekTo(Math.max(0, startMs));
            }
            if (idx > 0) player.removeMediaItems(0, idx);
            reportPosition();
            return;
        }
        player.setPlayWhenReady(false);
        player.setMediaItem(it, Math.max(0, startMs));
        player.prepare();
    }

    private void doPreload(String url) {
        MediaItem it = item(url);
        if (indexOf(it.mediaId) >= 0 || player.getMediaItemCount() == 0) return;
        player.addMediaItem(it);
    }

    private void doPlay() {
        if (player.getPlaybackState() == Player.STATE_IDLE && player.getMediaItemCount() > 0) player.prepare();
        player.setPlayWhenReady(true);
    }
}
