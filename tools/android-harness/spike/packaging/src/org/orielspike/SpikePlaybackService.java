// SPDX-License-Identifier: MIT
// THROWAWAY A0 spike: minimal Media3 MediaLibraryService that streams one URL (intent extra "url").
package org.orielspike;

import android.content.Intent;
import android.os.Bundle;
import android.util.Log;
import androidx.annotation.Nullable;
import androidx.media3.common.AudioAttributes;
import androidx.media3.common.C;
import androidx.media3.common.MediaItem;
import androidx.media3.common.MediaMetadata;
import androidx.media3.common.Player;
import androidx.media3.exoplayer.ExoPlayer;
import androidx.media3.session.LibraryResult;
import androidx.media3.session.MediaLibraryService;
import androidx.media3.session.MediaSession;
import com.google.common.collect.ImmutableList;
import com.google.common.util.concurrent.Futures;
import com.google.common.util.concurrent.ListenableFuture;

public class SpikePlaybackService extends MediaLibraryService {
    private static final String TAG = "ORIELSPIKE";
    private ExoPlayer player;
    private MediaLibrarySession session;
    private long tCreate;

    @Override public void onCreate() {
        super.onCreate();
        tCreate = System.currentTimeMillis();
        player = new ExoPlayer.Builder(this)
            .setAudioAttributes(new AudioAttributes.Builder()
                .setUsage(C.USAGE_MEDIA).setContentType(C.AUDIO_CONTENT_TYPE_SPEECH).build(), true)
            .setHandleAudioBecomingNoisy(true)
            .setWakeMode(C.WAKE_MODE_NETWORK)
            .build();
        player.addListener(new Player.Listener() {
            @Override public void onPlaybackStateChanged(int s) {
                Log.i(TAG, "player state=" + s + " pos=" + player.getCurrentPosition() + " t+" + (System.currentTimeMillis() - tCreate) + "ms");
            }
            @Override public void onIsPlayingChanged(boolean p) {
                Log.i(TAG, "isPlaying=" + p + " pos=" + player.getCurrentPosition());
            }
            @Override public void onPlayerError(androidx.media3.common.PlaybackException e) {
                Log.e(TAG, "player error " + e.getErrorCodeName() + " " + e.getMessage());
            }
        });
        session = new MediaLibrarySession.Builder(this, player, new MediaLibrarySession.Callback() {
            @Override public ListenableFuture<LibraryResult<MediaItem>> onGetLibraryRoot(
                    MediaLibrarySession s, MediaSession.ControllerInfo c, @Nullable LibraryParams p) {
                return Futures.immediateFuture(LibraryResult.ofItem(new MediaItem.Builder().setMediaId("root")
                    .setMediaMetadata(new MediaMetadata.Builder().setIsBrowsable(true).setIsPlayable(false).build()).build(), p));
            }
            @Override public ListenableFuture<LibraryResult<ImmutableList<MediaItem>>> onGetChildren(
                    MediaLibrarySession s, MediaSession.ControllerInfo c, String id, int page, int size, @Nullable LibraryParams p) {
                return Futures.immediateFuture(LibraryResult.ofItemList(ImmutableList.of(), p));
            }
        }).build();
        if (System.getProperty("spike.nocontroller") == null) {
            // Experiment: Media3 only promotes the service to the foreground when a controller (an Activity,
            // Android Auto, the system UI) is connected, not when the service is just started with an Intent.
            new androidx.media3.session.MediaController.Builder(this, session.getToken()).buildAsync();
        }
        final android.os.Handler h = new android.os.Handler(android.os.Looper.getMainLooper());
        h.postDelayed(new Runnable() { public void run() {
            Log.i(TAG, "JAVA position pos=" + player.getCurrentPosition() + "ms playing=" + player.isPlaying()
                + " state=" + player.getPlaybackState() + " buffered=" + player.getBufferedPosition());
            h.postDelayed(this, 30000); } }, 10000);
        Log.i(TAG, "service onCreate pid=" + android.os.Process.myPid());
    }

    @Override public int onStartCommand(Intent intent, int flags, int startId) {
        int r = super.onStartCommand(intent, flags, startId);
        // Explicit foreground promotion: Media3 did not do it for a service started with an Intent and no
        // connected controller (see a0-results.md). Real A2 code must make sure this happens on every start path.
        android.app.NotificationManager nm = getSystemService(android.app.NotificationManager.class);
        nm.createNotificationChannel(new android.app.NotificationChannel("spike", "Spike playback", android.app.NotificationManager.IMPORTANCE_LOW));
        android.app.Notification n = new android.app.Notification.Builder(this, "spike")
            .setSmallIcon(android.R.drawable.ic_media_play).setContentTitle("A0 spike playing").build();
        startForeground(1, n, android.content.pm.ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK);
        if (intent != null && intent.hasExtra("url")) {
            String url = intent.getStringExtra("url");
            Log.i(TAG, "onStartCommand play request (url not logged) pid=" + android.os.Process.myPid());
            player.setMediaItem(new MediaItem.Builder().setUri(url)
                .setMediaMetadata(new MediaMetadata.Builder().setTitle("A0 spike track").build()).build());
            player.prepare();
            player.play();
        } else if (intent != null && "stop".equals(intent.getAction())) {
            player.stop();
        }
        return r;
    }

    @Override public MediaLibrarySession onGetSession(MediaSession.ControllerInfo c) { return session; }

    @Override public void onTaskRemoved(@Nullable Intent rootIntent) {
        // Keep playing when the task is swiped away (the design's requirement); log it.
        Log.i(TAG, "onTaskRemoved isPlaying=" + player.isPlaying());
    }

    @Override public void onDestroy() {
        Log.i(TAG, "service onDestroy");
        session.release(); player.release(); super.onDestroy();
    }
}
