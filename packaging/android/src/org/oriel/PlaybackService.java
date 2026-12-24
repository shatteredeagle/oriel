// SPDX-License-Identifier: MIT
package org.oriel;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.service.notification.StatusBarNotification;
import android.os.Handler;
import android.os.Looper;
import android.media.AudioDeviceCallback;
import android.media.AudioDeviceInfo;
import android.media.AudioManager;
import android.util.Log;
import androidx.annotation.Nullable;
import androidx.media3.session.DefaultMediaNotificationProvider;
import androidx.media3.session.MediaLibraryService;
import androidx.media3.session.MediaSession;

/**
 * The Media3 service (design 5.2, 5.5): owns the notification, the foreground state and the
 * MediaLibrarySession. It runs in the ":core" process together with the headless Qt core (A0 finding:
 * the service and the core must share a process). ExoPlayer lives in PlayerBridge, the session wraps BookPlayer.
 */
public class PlaybackService extends MediaLibraryService {
    private static final String TAG = "OrielService";
    static final int NOTIFICATION_ID = DefaultMediaNotificationProvider.DEFAULT_NOTIFICATION_ID;
    static final String CHANNEL_ID = "oriel_playback";
    private static final long IDLE_GRACE_MS = 15_000;
    /**
     * After a pause the service stays in the foreground this long (then lets go, as before). Samsung's freezer froze the
     * ":core" process ~15 s after the service was destroyed while paused, and a head-unit "play" then hit a frozen process.
     * A foreground media service keeps the process out of the freezer, and a play from the car (a background start) finds
     * the service already foreground, which Android 17's audio hardening wants for the focus request to count.
     */
    static final long PAUSED_FOREGROUND_MS = 10 * 60_000;
    private long pausedSince;                       // elapsedRealtime of the first non-playing update, 0 while playing
    private final Runnable graceEnd = new Runnable() {
        @Override public void run() {
            OrielLog.i(TAG, "paused-foreground grace over, letting the notification go");
            if (session != null) onUpdateNotification(session, false);
        }
    };
    private AudioManager audio;
    private final AudioDeviceCallback deviceCallback = new AudioDeviceCallback() {
        @Override public void onAudioDevicesAdded(AudioDeviceInfo[] d) { for (AudioDeviceInfo i : d) if (i.isSink()) OrielLog.i(TAG, "audio output added: " + describe(i)); }
        @Override public void onAudioDevicesRemoved(AudioDeviceInfo[] d) { for (AudioDeviceInfo i : d) if (i.isSink()) OrielLog.w(TAG, "audio output removed: " + describe(i)); }
    };
    private AudioManager.OnCommunicationDeviceChangedListener commListener;

    private static String describe(AudioDeviceInfo i) { return "type=" + i.getType() + " id=" + i.getId() + " name=" + i.getProductName(); }

    private final Handler handler = new Handler(Looper.getMainLooper());
    private MediaLibrarySession session;
    private BookPlayer book;
    private SessionActions actions;
    private static final long SYNC_CHECK_DELAY_MS = 20_000;
    private final Runnable syncCheck = new Runnable() {
        @Override public void run() {
            if (!book.isPlayingNow() && PendingSyncJob.hasPending(PlaybackService.this)) PendingSyncJob.schedule(PlaybackService.this);
        }
    };
    private final Runnable idleCheck = new Runnable() {
        @Override public void run() {
            // Started (by a button, a car, the core) but nothing came to play: do not sit in the foreground.
            if (!book.hasBookLoaded()) {
                OrielLog.i(TAG, "idle after start, stopping");
                stopForeground(STOP_FOREGROUND_REMOVE);
                stopSelf();
            }
        }
    };

    @Override public void onCreate() {
        super.onCreate();
        OrielLog.init(this);
        OrielLog.i(TAG, "onCreate pid=" + android.os.Process.myPid() + " sdk=" + android.os.Build.VERSION.SDK_INT + " device=" + android.os.Build.MODEL);
        createChannel();
        // Foreground first: PlayerBridge.create() below drains queued commands, and a queued "play" requests audio focus.
        // Android 17 ignores the focus request of an app that is not foreground yet ("AudioHardening focus request ignored").
        promote();
        audio = getSystemService(AudioManager.class);
        audio.registerAudioDeviceCallback(deviceCallback, handler);
        if (android.os.Build.VERSION.SDK_INT >= 31) {
            commListener = d -> OrielLog.i(TAG, "communication device now " + (d == null ? "none" : describe(d)));
            audio.addOnCommunicationDeviceChangedListener(getMainExecutor(), commListener);
        }
        StringBuilder outs = new StringBuilder();
        for (AudioDeviceInfo i : audio.getDevices(AudioManager.GET_DEVICES_OUTPUTS)) outs.append(' ').append(i.getType()).append(':').append(i.getProductName());
        OrielLog.i(TAG, "audio outputs at start:" + outs);
        PlayerBridge.create(this);
        book = new BookPlayer(this, Looper.getMainLooper());
        actions = new SessionActions(this, SessionBridge.model);
        DefaultMediaNotificationProvider provider = new DefaultMediaNotificationProvider.Builder(this)
            .setNotificationId(NOTIFICATION_ID).setChannelId(CHANNEL_ID).setChannelName(res("string", "oriel_playback_channel")).build();
        provider.setSmallIcon(res("drawable", "ic_oriel_notification"));
        setMediaNotificationProvider(provider);
        MediaLibrarySession.Builder sb = new MediaLibrarySession.Builder(this, book, new AutoSessionCallback(new LibraryCallback(this), actions));
        Intent launch = getPackageManager().getLaunchIntentForPackage(getPackageName());
        if (launch != null)
            sb.setSessionActivity(PendingIntent.getActivity(this, 0, launch, PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT));
        session = sb.build();
        // Car and notification buttons (speed, sleep timer, bookmark, skip 30 s), reserved chapter slots, non-fatal errors.
        session.setSessionExtras(SessionActions.sessionExtras(null));
        actions.bind(session);
        book.setButtonsRefresh(actions::refresh);
        book.setErrorSink(session::sendError);
        CarState.start(this);
        // Media3 registers a session with its service only when the first controller binds, and its notification
        // manager ignores sessions that are not registered: that is why the A0 spike saw no promotion without a
        // controller. Register it now.
        addSession(session);
        // Any start path (media button, Android Auto, the UI) needs the C++ core behind the session: boot it if it is not up.
        org.oriel.core.CoreHost.ensureStarted(this);
        OrielLog.i(TAG, "created; core ready=" + NativeBridge.isReady());
    }

    private void promote() {
        Notification n = null;
        try {
            for (StatusBarNotification sbn : getSystemService(NotificationManager.class).getActiveNotifications())
                if (sbn.getId() == NOTIFICATION_ID) n = sbn.getNotification();
        } catch (RuntimeException e) { /* placeholder below */ }
        if (n == null) {
            n = new Notification.Builder(this, CHANNEL_ID)
                .setSmallIcon(res("drawable", "ic_oriel_notification"))
                .setContentTitle(getString(res("string", "oriel_app_name")))
                .setCategory(Notification.CATEGORY_TRANSPORT)
                .setOngoing(true).build();
        }
        try {
            // The three-argument form is API 29; minSdk is 28.
            if (android.os.Build.VERSION.SDK_INT >= 29) startForeground(NOTIFICATION_ID, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK);
            else startForeground(NOTIFICATION_ID, n);
            OrielLog.i(TAG, "startForeground ok");
            // A service that was only bound has no onStartCommand: do not sit in the foreground with a placeholder.
            handler.removeCallbacks(idleCheck);
            handler.postDelayed(idleCheck, IDLE_GRACE_MS);
        } catch (RuntimeException | LinkageError e) {
            OrielLog.e(TAG, "startForeground failed: " + e, e);
        }
    }

    // Resources are looked up by name: the application id (and with it the R class) is not fixed yet (design 11).
    private int res(String type, String name) { return getResources().getIdentifier(name, type, getPackageName()); }

    private void createChannel() {
        NotificationManager nm = getSystemService(NotificationManager.class);
        nm.createNotificationChannel(new NotificationChannel(CHANNEL_ID, getString(res("string", "oriel_playback_channel")), NotificationManager.IMPORTANCE_LOW));
    }

    /**
     * A0 finding: Media3 does not promote a service that was started with startForegroundService() and has no
     * connected controller. So every start path promotes it here, at once, with a notification that has the id
     * Media3 uses, so its own notification replaces this one when the first state arrives.
     */
    @Override public int onStartCommand(@Nullable Intent intent, int flags, int startId) {
        int r = super.onStartCommand(intent, flags, startId);
        OrielLog.i(TAG, "onStartCommand action=" + (intent == null ? "null" : intent.getAction()) + " flags=" + flags);
        // Media3 re-sends the start intent to itself when it wants the foreground; the notification it posted must
        // survive that, so promote() reuses the one that is showing and falls back to a placeholder.
        promote();
        handler.removeCallbacks(idleCheck);
        handler.postDelayed(idleCheck, IDLE_GRACE_MS);
        return r;
    }

    @Override public void onUpdateNotification(MediaSession s, boolean startInForegroundRequired) {
        boolean playing = book.isPlayingNow();
        boolean keep = startInForegroundRequired;
        long now = android.os.SystemClock.elapsedRealtime();
        handler.removeCallbacks(graceEnd);
        if (playing || startInForegroundRequired) pausedSince = 0;
        else if (book.hasBookLoaded()) {
            if (pausedSince == 0) pausedSince = now;
            long left = PAUSED_FOREGROUND_MS - (now - pausedSince);
            if (left > 0) { keep = true; handler.postDelayed(graceEnd, left); }
        }
        OrielLog.i(TAG, "onUpdateNotification startInForeground=" + startInForegroundRequired + " keepForeground=" + keep + " modelPlaying=" + playing
            + " state=" + s.getPlayer().getPlaybackState() + " playWhenReady=" + s.getPlayer().getPlayWhenReady());
        try {
            super.onUpdateNotification(s, keep);
        } catch (RuntimeException e) {
            OrielLog.e(TAG, "onUpdateNotification(" + keep + ") failed, retrying with " + startInForegroundRequired + ": " + e, e);
            super.onUpdateNotification(s, startInForegroundRequired);
        }
        // Playback stopped: if progress is still waiting to upload, let the system wake the core when a network exists.
        handler.removeCallbacks(syncCheck);
        if (!book.isPlayingNow()) handler.postDelayed(syncCheck, SYNC_CHECK_DELAY_MS);
    }

    @Override public MediaLibrarySession onGetSession(MediaSession.ControllerInfo controllerInfo) { return session; }

    // Swiping the Activity away must not stop playback (design 5.6): the default would stop a paused service.
    @Override public void onTaskRemoved(@Nullable Intent rootIntent) { OrielLog.i(TAG, "onTaskRemoved playing=" + book.isPlayingNow()); }

    @Override public void onDestroy() {
        OrielLog.w(TAG, "onDestroy modelStatus=" + SessionBridge.model.status + " bookLoaded=" + book.hasBookLoaded() + " core ready=" + NativeBridge.isReady());
        handler.removeCallbacks(idleCheck);
        handler.removeCallbacks(graceEnd);
        try {
            audio.unregisterAudioDeviceCallback(deviceCallback);
            if (commListener != null) audio.removeOnCommunicationDeviceChangedListener(commListener);
        } catch (RuntimeException e) { /* gone */ }
        handler.removeCallbacks(syncCheck);
        if (PendingSyncJob.hasPending(this)) PendingSyncJob.schedule(this);   // the service is going away with an upload waiting
        CarState.stop(this);
        session.release();
        book.release2();
        PlayerBridge.destroy();
        super.onDestroy();
    }
}
