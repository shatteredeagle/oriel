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
import androidx.media3.exoplayer.ExoPlayer;
import androidx.media3.exoplayer.analytics.AnalyticsListener;
import androidx.media3.exoplayer.audio.AudioSink;
import androidx.media3.common.DeviceInfo;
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
    private static final List<Queued> pending = new ArrayList<>();   // main thread only
    /** A queued command older than this is dropped on replay: the user is not waiting for it any more (R2-17a). */
    static final long PENDING_TTL_MS = 20_000;
    // Settings the core pushes at every start (volume, mute, rate): kept here and applied when the service exists, never
    // the reason to start it (a foreground service with a placeholder notification for nothing). Main thread only.
    private static Float pendingVolume, pendingRate;
    private static Boolean pendingMuted;
    // The audiobook EQ (docs/eq.md), kept across the service's life like the settings above; a new player starts with it.
    private static volatile EqSpec eqSpec = EqSpec.OFF;
    private static PlayerBridge instance;                        // main thread only
    private static Context appContext;
    private static boolean startRequested;
    private static boolean uiVisible;
    // The source the core asked for last, kept across the service's life. The Media3 service (and with it this ExoPlayer) is
    // destroyed a while after a pause, but the C++ core lives on and still believes its source is loaded: without this a
    // play from a car or the notification hit an empty player, the core said "playing" and nothing ever advanced
    // (the wireless Android Auto report). Main thread only. Never logged (it can carry a token).
    private static String lastSourceUrl;
    private static long lastPosMs;
    private static final long HEARTBEAT_MS = 10_000;
    private static final int STALL_BEATS = 3;

    private interface Cmd { void run(PlayerBridge b); }
    private static final class Queued {
        final Cmd cmd; final boolean play; final long at = android.os.SystemClock.elapsedRealtime();
        Queued(Cmd c, boolean play) { cmd = c; this.play = play; }
    }

    private final ExoPlayer player;
    private final EqAudioProcessor eq = new EqAudioProcessor();
    private final SameOriginDataSource.Factory http;
    private boolean lastBuffering;
    private final StallDetector stall = new StallDetector(STALL_BEATS);
    private long underruns, underrunTotalMs;
    private final Runnable heartbeat = new Runnable() {
        @Override public void run() {
            try { beat(); } catch (RuntimeException e) { OrielLog.w(TAG, "heartbeat failed: " + e); }
            MAIN.postDelayed(this, HEARTBEAT_MS);
        }
    };
    private final Runnable reporter = new Runnable() {
        @Override public void run() {
            if (player.getPlayWhenReady()) reportPosition();
            MAIN.postDelayed(this, uiVisible ? 250 : 1000);
        }
    };

    // ---- static API for C++ (any thread) ----------------------------------------------------

    // The Cloudflare Access service token (docs/remote-access.md), pushed by the core before every source; blank when none.
    private static volatile String accessId = "", accessSecret = "";
    public static void setAccessHeaders(String id, String secret) { accessId = id == null ? "" : id; accessSecret = secret == null ? "" : secret; }

    // The Oriel gateway session (X-Oriel-Session, docs/remote-access.md): a header, never part of the url; blank when not in gateway mode.
    private static volatile String gatewaySession = "";
    public static void setGatewaySession(String token) {
        gatewaySession = token == null ? "" : token;
        // A setting (R3P-13): a renewal every ~25 min must not start the foreground service for a parked book. A service
        // created later reads the value in item().
        postSetting(NOOP, new Cmd() { public void run(PlayerBridge b) { b.refreshHttpProperties(); } });
    }

    // The access token the core holds now (R3P-2). It wins over the token cut out of a url: a book's urls were made with the
    // token of the time the book was loaded, which may have expired. Blank: use the url's token. Never logged.
    private static volatile String bearer = "";
    public static void setBearer(String token) {
        bearer = token == null ? "" : token;
        postSetting(NOOP, new Cmd() { public void run(PlayerBridge b) { b.refreshHttpProperties(); } });
    }
    private static final Runnable NOOP = new Runnable() { public void run() { } };

    /** Gives the bridge a Context to start the playback service with. */
    public static void attach(Context ctx) { appContext = ctx.getApplicationContext(); OrielLog.init(appContext); }

    /** The source generation the position and finish reports now belong to (set when a setSource is applied; see NativeBridge.position). */
    static volatile int reportGen;
    /**
     * The source is remembered at once (newest wins, never expired) and applied when the service runs; with no service it
     * starts nothing: a parked book at every core start must not raise a foreground service and a notification (R3P-8). The first
     * Play starts the service and create() restores the remembered source and position.
     */
    public static void setSource(final String url, final long startMs, final int gen) {
        MAIN.post(new Runnable() {
            @Override public void run() {
                reportGen = gen;
                if (instance != null) { instance.doSetSource(url, startMs); return; }
                lastSourceUrl = url;
                lastPosMs = Math.max(0, startMs);
            }
        });
    }
    /** The next file is only worth reading while a player exists; with no service it is dropped. */
    public static void preload(final String url) {
        MAIN.post(new Runnable() { @Override public void run() { if (instance != null) instance.doPreload(url); } });
    }
    public static void play() { post(new Cmd() { public void run(PlayerBridge b) { b.doPlay(); } }, true, false); }
    public static void pause() { post(new Cmd() { public void run(PlayerBridge b) { OrielLog.i(TAG, "pause requested by the core"); b.player.setPlayWhenReady(false); } }, false, true); }
    public static void seek(final long ms) {
        MAIN.post(new Runnable() {
            @Override public void run() {
                if (instance != null) { instance.player.seekTo(Math.max(0, ms)); instance.reportPosition(); return; }
                if (lastSourceUrl != null) lastPosMs = Math.max(0, ms);   // parked: the position the service will restore
            }
        });
    }
    public static void setRate(final float rate) { postSetting(new Runnable() { public void run() { pendingRate = rate; } }, new Cmd() { public void run(PlayerBridge b) { b.player.setPlaybackParameters(new PlaybackParameters(rate, 1f)); } }); }
    /** The "pause when headphones are unplugged" setting (ACTION_AUDIO_BECOMING_NOISY: wired, Bluetooth, USB audio). Media3
     *  registers the receiver while the player plays; the flag is applied now, or when the player is created. */
    public static void setPauseOnUnplug(final boolean on) {
        if (!UnplugSetting.set(on)) return;
        OrielLog.i(TAG, "pause on unplug " + on);
        // A setting (R3P-13): UnplugSetting already holds the value for a service created later; starts nothing.
        postSetting(NOOP, new Cmd() { public void run(PlayerBridge b) { b.player.setHandleAudioBecomingNoisy(on); } });
    }
    /**
     * The audiobook EQ, in the wire form of abp::eq::toWire. Applied live (a ~20 ms crossfade, no player rebuild) when the
     * service runs and remembered for one created later; starts nothing. A malformed string is ignored.
     */
    public static void setEq(final String wire) {
        final EqSpec spec = EqSpec.parse(wire);
        if (spec == null) { OrielLog.w(TAG, "ignoring a malformed EQ profile"); return; }
        eqSpec = spec;
        MAIN.post(new Runnable() {
            @Override public void run() { if (instance != null) instance.eq.setSpec(spec); }
        });
    }
    public static void setVolume(final float v) { postSetting(new Runnable() { public void run() { pendingVolume = v; } }, new Cmd() { public void run(PlayerBridge b) { b.applyUserVolume(v); } }); }
    public static void setMuted(final boolean m) { postSetting(new Runnable() { public void run() { pendingMuted = m; } }, new Cmd() { public void run(PlayerBridge b) { b.applyMuted(m); } }); }
    public static void stop() {
        // The remembered source goes whether or not the service runs, else the next service start fetches the previous book (R3P-8).
        MAIN.post(new Runnable() { @Override public void run() { lastSourceUrl = null; lastPosMs = 0; } });
        post(new Cmd() { public void run(PlayerBridge b) { lastSourceUrl = null; OrielLog.i(TAG, "stop requested by the core"); b.player.stop(); b.player.clearMediaItems(); } }, false, true);
    }

    /** 250 ms position reports while a UI client is visible, 1 s otherwise. */
    public static void setUiVisible(final boolean visible) { MAIN.post(new Runnable() { public void run() { uiVisible = visible; } }); }

    // ---- service side ------------------------------------------------------------------------

    /** Main thread. Called by PlaybackService.onCreate(). */
    static PlayerBridge create(Context ctx) {
        if (instance != null) return instance;
        instance = new PlayerBridge(ctx);
        instance.restoreSource("service created");
        if (pendingVolume != null) instance.applyUserVolume(pendingVolume);
        if (pendingMuted != null) instance.applyMuted(pendingMuted);
        if (pendingRate != null) instance.player.setPlaybackParameters(new PlaybackParameters(pendingRate, 1f));
        List<Queued> todo = new ArrayList<>(pending);
        pending.clear();
        long now = android.os.SystemClock.elapsedRealtime();
        for (Queued q : todo) {
            if (now - q.at > PENDING_TTL_MS) { OrielLog.w(TAG, "dropping a stale queued command (" + (now - q.at) + " ms old)"); continue; }
            q.cmd.run(instance);
        }
        return instance;
    }

    /** Main thread. Called by PlaybackService.onDestroy(). */
    static void destroy() {
        startRequested = false;
        if (instance != null) { instance.release(); instance = null; }
    }

    static PlayerBridge get() { return instance; }

    ExoPlayer exo() { return player; }

    private static void post(final Cmd c) { post(c, false, false); }

    /**
     * @param play  a Play: it is queued, and cancelled by a later halt
     * @param halt  Pause or Stop: with no service there is nothing to halt, so it starts nothing and cancels every queued Play
     */
    private static void post(final Cmd c, final boolean play, final boolean halt) {
        MAIN.post(new Runnable() {
            @Override public void run() {
                if (instance != null) { c.run(instance); return; }
                if (halt) {
                    for (java.util.Iterator<Queued> it = pending.iterator(); it.hasNext();) if (it.next().play) it.remove();
                    OrielLog.i(TAG, "halt with no service: queued plays cancelled, nothing started");
                    return;
                }
                pending.add(new Queued(c, play));
                ensureService();
            }
        });
    }

    /** A setting the core applies at every start: applied now when the service runs, else remembered for create(); starts nothing. */
    private static void postSetting(final Runnable remember, final Cmd c) {
        MAIN.post(new Runnable() {
            @Override public void run() {
                remember.run();   // always: a service created later must not start from an older value
                if (instance != null) c.run(instance);
            }
        });
    }

    private static void ensureService() {
        if (startRequested || appContext == null) return;
        startRequested = true;
        OrielLog.i(TAG, "starting the playback service for a queued command");
        try {
            appContext.startForegroundService(new Intent(appContext, PlaybackService.class));
        } catch (RuntimeException e) {
            startRequested = false;
            OrielLog.e(TAG, "cannot start the playback service: " + e);
        }
    }

    private PlayerBridge(Context ctx) {
        // Not DefaultHttpDataSource (R3S-2): it follows a redirect to any host and re-sends the token headers there.
        http = new SameOriginDataSource.Factory();
        eq.setSpec(eqSpec);
        // The EQ is an AudioProcessor in the audio sink (EqRenderersFactory). Offload is never enabled: it would bypass it.
        player = new ExoPlayer.Builder(ctx, new EqRenderersFactory(ctx, eq))
            .setMediaSourceFactory(new DefaultMediaSourceFactory(new DefaultDataSource.Factory(ctx, http)))
            .setAudioAttributes(new AudioAttributes.Builder()
                .setUsage(C.USAGE_MEDIA).setContentType(C.AUDIO_CONTENT_TYPE_SPEECH).build(), true)
            .setHandleAudioBecomingNoisy(UnplugSetting.get())
            .setWakeMode(C.WAKE_MODE_NETWORK)   // CPU wake lock + Wi-Fi lock while playing
            .build();
        player.addAnalyticsListener(new AnalyticsListener() {
            @Override public void onAudioUnderrun(AnalyticsListener.EventTime t, int bufferSize, long bufferSizeMs, long elapsedSinceLastFeedMs) {
                underruns++; underrunTotalMs += elapsedSinceLastFeedMs;
                OrielLog.w(TAG, "audio underrun bufferSize=" + bufferSize + " bufferMs=" + bufferSizeMs + " sinceLastFeedMs=" + elapsedSinceLastFeedMs);
            }
            @Override public void onAudioSinkError(AnalyticsListener.EventTime t, Exception e) { OrielLog.e(TAG, "audio sink error: " + e, e); }
            @Override public void onAudioCodecError(AnalyticsListener.EventTime t, Exception e) { OrielLog.e(TAG, "audio codec error: " + e, e); }
            @Override public void onAudioTrackInitialized(AnalyticsListener.EventTime t, AudioSink.AudioTrackConfig c) {
                OrielLog.i(TAG, "AudioTrack initialized rate=" + c.sampleRate + " channelConfig=" + c.channelConfig + " bufferSize=" + c.bufferSize);
            }
            @Override public void onAudioTrackReleased(AnalyticsListener.EventTime t, AudioSink.AudioTrackConfig c) { OrielLog.i(TAG, "AudioTrack released"); }
            @Override public void onAudioPositionAdvancing(AnalyticsListener.EventTime t, long playoutStartSystemTimeMs) { OrielLog.i(TAG, "audio position advancing"); }
        });
        player.addListener(new Player.Listener() {
            @Override public void onPlaybackStateChanged(int state) {
                OrielLog.i(TAG, "playbackState=" + stateName(state) + " playWhenReady=" + player.getPlayWhenReady() + " pos=" + player.getCurrentPosition());
                updateBuffering();
                if (state == Player.STATE_READY) reportPosition();
                if (state == Player.STATE_ENDED) NativeBridge.finished();
            }
            @Override public void onPlaybackSuppressionReasonChanged(int reason) {
                OrielLog.w(TAG, "playbackSuppressionReason=" + reason + (reason == Player.PLAYBACK_SUPPRESSION_REASON_TRANSIENT_AUDIO_FOCUS_LOSS ? " (transient audio focus loss)" : reason == 0 ? " (none)" : ""));
                updateBuffering();
            }
            @Override public void onIsPlayingChanged(boolean isPlaying) { OrielLog.i(TAG, "isPlaying=" + isPlaying + " pos=" + player.getCurrentPosition()); }
            @Override public void onDeviceInfoChanged(DeviceInfo d) { OrielLog.i(TAG, "deviceInfo playbackType=" + d.playbackType + " maxVolume=" + d.maxVolume); }
            @Override public void onAudioSessionIdChanged(int id) { OrielLog.i(TAG, "audioSessionId=" + id); }
            @Override public void onAudioAttributesChanged(AudioAttributes a) { OrielLog.i(TAG, "audioAttributes usage=" + a.usage + " content=" + a.contentType); }
            @Override public void onMediaItemTransition(MediaItem item, int reason) {
                // The preloaded next file took over without a gap: the controller then calls setSource() with
                // that file, which adopts it (see doSetSource).
                if (reason == Player.MEDIA_ITEM_TRANSITION_REASON_AUTO) NativeBridge.finished();
            }
            @Override public void onPlayWhenReadyChanged(boolean playWhenReady, int reason) {
                OrielLog.i(TAG, "playWhenReady=" + playWhenReady + " reason=" + reasonName(reason) + " state=" + stateName(player.getPlaybackState())
                    + " suppression=" + player.getPlaybackSuppressionReason());
                if (playWhenReady) return;
                if (reason == Player.PLAY_WHEN_READY_CHANGE_REASON_AUDIO_FOCUS_LOSS)
                    NativeBridge.systemPause(NativeBridge.PAUSE_FOCUS_LOSS);
                else if (reason == Player.PLAY_WHEN_READY_CHANGE_REASON_AUDIO_BECOMING_NOISY)
                    NativeBridge.systemPause(NativeBridge.PAUSE_BECOMING_NOISY);
                else if (reason != Player.PLAY_WHEN_READY_CHANGE_REASON_USER_REQUEST)
                    NativeBridge.systemPause(NativeBridge.PAUSE_OTHER);
            }
            @Override public void onPlayerError(PlaybackException e) {
                OrielLog.e(TAG, "player error " + e.getErrorCodeName() + " " + e.getMessage(), e);
                NativeBridge.error(e.getErrorCodeName() + ": " + String.valueOf(e.getMessage())
                    + (e.getCause() != null ? " (" + e.getCause().getClass().getSimpleName() + ": " + e.getCause().getMessage() + ")" : ""));
                NativeBridge.buffering(false);
            }
        });
        MAIN.postDelayed(reporter, 1000);
        MAIN.postDelayed(heartbeat, HEARTBEAT_MS);
        OrielLog.i(TAG, "bridge created, remembered source=" + (lastSourceUrl != null));
    }

    private void release() {
        MAIN.removeCallbacks(reporter);
        MAIN.removeCallbacks(heartbeat);
        MAIN.removeCallbacks(playCheck);
        if (player.getMediaItemCount() > 0 && lastSourceUrl != null) lastPosMs = Math.max(0, player.getCurrentPosition());
        OrielLog.i(TAG, "bridge released state=" + stateName(player.getPlaybackState()) + " playWhenReady=" + player.getPlayWhenReady() + " pos=" + lastPosMs);
        player.release();
    }

    private void updateBuffering() {
        boolean b = player.getPlaybackState() == Player.STATE_BUFFERING
            || (player.getPlayWhenReady() && player.getPlaybackSuppressionReason() != Player.PLAYBACK_SUPPRESSION_REASON_NONE);
        if (b != lastBuffering) { lastBuffering = b; NativeBridge.buffering(b); }
    }

    private void reportPosition() {
        int s = player.getPlaybackState();
        if (s == Player.STATE_READY || s == Player.STATE_BUFFERING) {
            long p = player.getCurrentPosition();
            lastPosMs = p;
            NativeBridge.position(p);
        }
    }

    private float userVolume = 1f;
    private boolean muted;
    private void applyUserVolume(float v) { userVolume = Math.max(0f, Math.min(1f, v)); applyVolume(); }
    private void applyMuted(boolean m) { muted = m; applyVolume(); }
    private void applyVolume() { player.setVolume(muted ? 0f : userVolume); }

    // The token travels in a header; the item's id and uri never contain it.
    private String lastBearer;
    /** The gateway session rolled (every ~30 min): later requests (a seek, a re-open) of the current stream carry the new one. */
    private void refreshHttpProperties() {
        if (lastBearer != null && !bearer.isEmpty()) lastBearer = bearer;
        if (http != null) http.setDefaultRequestProperties(UrlAuth.requestProperties(lastBearer, accessId, accessSecret, gatewaySession));
    }

    private MediaItem item(String url) {
        String[] parts = UrlAuth.split(url);
        // One factory serves every stream of this server, so the properties are replaced as a whole each time.
        lastBearer = bearer.isEmpty() ? parts[1] : bearer;
        http.setDefaultRequestProperties(UrlAuth.requestProperties(lastBearer, accessId, accessSecret, gatewaySession));
        return new MediaItem.Builder().setMediaId(parts[0]).setUri(Uri.parse(parts[0])).build();
    }

    private int indexOf(String id) {
        for (int i = 0; i < player.getMediaItemCount(); i++)
            if (id.equals(player.getMediaItemAt(i).mediaId)) return i;
        return -1;
    }

    private void doSetSource(String url, long startMs) {
        lastSourceUrl = url;
        lastPosMs = Math.max(0, startMs);
        OrielLog.i(TAG, "setSource start=" + startMs + " ms " + UrlAuth.split(url)[0]);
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
        OrielLog.i(TAG, "play requested by the core: state=" + stateName(player.getPlaybackState()) + " items=" + player.getMediaItemCount()
            + " playWhenReady=" + player.getPlayWhenReady());
        if (player.getMediaItemCount() == 0) {
            // The player has nothing to play. The core believes it has a source: reload it, else tell the core instead of
            // sitting in "playing" with a silent, motionless clock.
            if (!restoreSource("play on an empty player")) {
                OrielLog.e(TAG, "play with no source at all: telling the core");
                NativeBridge.error("Playback lost its audio source; open the book again");
                NativeBridge.systemPause(NativeBridge.PAUSE_OTHER);
                return;
            }
        }
        if (player.getPlaybackState() == Player.STATE_IDLE && player.getMediaItemCount() > 0) player.prepare();
        player.setPlayWhenReady(true);
        MAIN.removeCallbacks(playCheck);
        MAIN.postDelayed(playCheck, 2500);
    }

    /** Puts the remembered source back on an empty player, paused at the remembered position. */
    private boolean restoreSource(String why) {
        if (lastSourceUrl == null || player.getMediaItemCount() > 0) return false;
        OrielLog.w(TAG, "restoring the source (" + why + ") at " + lastPosMs + " ms");
        player.setPlayWhenReady(false);
        player.setMediaItem(item(lastSourceUrl), Math.max(0, lastPosMs));
        player.prepare();
        return true;
    }

    private final Runnable playCheck = new Runnable() {
        @Override public void run() {
            if (!player.getPlayWhenReady()) return;
            if (player.getPlaybackState() == Player.STATE_READY && !player.isPlaying() && player.getPlaybackSuppressionReason() == Player.PLAYBACK_SUPPRESSION_REASON_NONE)
                OrielLog.w(TAG, "2.5 s after play: playWhenReady but not playing, no suppression reason (audio hardening or focus?)");
            else OrielLog.i(TAG, "2.5 s after play: isPlaying=" + player.isPlaying() + " state=" + stateName(player.getPlaybackState()) + " suppression=" + player.getPlaybackSuppressionReason());
        }
    };

    // ---- diagnostics -------------------------------------------------------------------------------------

    static String stateName(int s) {
        return s == Player.STATE_IDLE ? "IDLE" : s == Player.STATE_BUFFERING ? "BUFFERING" : s == Player.STATE_READY ? "READY" : s == Player.STATE_ENDED ? "ENDED" : "?" + s;
    }

    static String reasonName(int r) {
        switch (r) {
            case Player.PLAY_WHEN_READY_CHANGE_REASON_USER_REQUEST: return "USER_REQUEST";
            case Player.PLAY_WHEN_READY_CHANGE_REASON_AUDIO_FOCUS_LOSS: return "AUDIO_FOCUS_LOSS";
            case Player.PLAY_WHEN_READY_CHANGE_REASON_AUDIO_BECOMING_NOISY: return "AUDIO_BECOMING_NOISY";
            case Player.PLAY_WHEN_READY_CHANGE_REASON_REMOTE: return "REMOTE";
            case Player.PLAY_WHEN_READY_CHANGE_REASON_END_OF_MEDIA_ITEM: return "END_OF_MEDIA_ITEM";
            case Player.PLAY_WHEN_READY_CHANGE_REASON_SUPPRESSED_TOO_LONG: return "SUPPRESSED_TOO_LONG";
            default: return "?" + r;
        }
    }

    /** Every 10 s while the player is meant to be playing: the facts needed to tell a stall from a pause afterwards. */
    private void beat() {
        if (!player.getPlayWhenReady()) { stall.reset(); return; }
        long pos = player.getCurrentPosition();
        boolean playing = player.isPlaying();
        String core = NativeBridge.pingStatus();
        OrielLog.i(TAG, "heartbeat pos=" + pos + " buffered=" + player.getBufferedPosition() + " state=" + stateName(player.getPlaybackState())
            + " isPlaying=" + playing + " suppression=" + player.getPlaybackSuppressionReason() + " underruns=" + underruns + "/" + underrunTotalMs + "ms"
            + " core=" + core + " car=" + CarState.last());
        boolean stalled = stall.beat(true, playing, pos);
        if (player.getPlaybackState() == Player.STATE_IDLE)
            OrielLog.e(TAG, "playWhenReady with an IDLE player (items=" + player.getMediaItemCount() + "): nothing can advance");
        if (stalled) {
            OrielLog.e(TAG, "STALL: position " + pos + " has not moved for " + stall.stillBeats() * HEARTBEAT_MS / 1000 + " s while isPlaying");
            dumpThreads();
        }
        NativeBridge.sendPing();
    }

    /** Main, Qt, ExoPlayer, playback and audio threads, 14 frames each. Called on a stall. */
    static void dumpThreads() {
        StringBuilder sb = new StringBuilder("thread dump:");
        for (java.util.Map.Entry<Thread, StackTraceElement[]> e : Thread.getAllStackTraces().entrySet()) {
            String n = e.getKey().getName();
            String ln = n.toLowerCase(java.util.Locale.ROOT);
            if (!(n.equals("main") || ln.contains("qt") || ln.contains("exo") || ln.contains("playback") || ln.contains("oriel") || ln.contains("audio"))) continue;
            sb.append("\n  \"").append(n).append("\" ").append(e.getKey().getState());
            StackTraceElement[] st = e.getValue();
            for (int i = 0; i < Math.min(st.length, 14); i++) sb.append("\n      at ").append(st[i]);
        }
        OrielLog.w(TAG, sb.toString());
    }
}
