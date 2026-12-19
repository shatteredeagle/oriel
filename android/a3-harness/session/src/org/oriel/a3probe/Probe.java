// SPDX-License-Identifier: MIT
package org.oriel.a3probe;

import android.app.Service;
import android.content.ComponentName;
import android.content.Intent;
import android.media.MediaDescription;
import android.media.MediaMetadata;
import android.media.browse.MediaBrowser;
import android.media.session.MediaController;
import android.media.session.PlaybackState;
import android.os.Bundle;
import android.os.IBinder;
import android.util.Log;
import java.util.List;

/** cmd: dump | play | pause | next | prev | custom:<action> | children:<id> | art (opens the artwork uri of the playing item) | disconnect */
public class Probe extends Service {
    static final String T = "A3PROBE";
    MediaBrowser browser;
    MediaController ctl;

    @Override public IBinder onBind(Intent i) { return null; }

    @Override public int onStartCommand(Intent in, int f, int id) {
        final String cmd = in == null ? "dump" : in.getStringExtra("cmd");
        android.app.NotificationManager nm = getSystemService(android.app.NotificationManager.class);
        nm.createNotificationChannel(new android.app.NotificationChannel("p", "probe", android.app.NotificationManager.IMPORTANCE_MIN));
        startForeground(77, new android.app.Notification.Builder(this, "p").setSmallIcon(android.R.drawable.ic_media_play).setContentTitle("a3probe").build(),
            android.content.pm.ServiceInfo.FOREGROUND_SERVICE_TYPE_DATA_SYNC);
        if (browser == null) {
            Bundle hints = new Bundle();
            hints.putInt("android.media.browse.CONTENT_STYLE_SUPPORTED", 1);
            browser = new MediaBrowser(this, new ComponentName("org.oriel.client", "org.oriel.PlaybackService"), new MediaBrowser.ConnectionCallback() {
                @Override public void onConnected() {
                    ctl = new MediaController(Probe.this, browser.getSessionToken());
                    Log.i(T, "connected, root=" + browser.getRoot());
                    run(cmd);
                }
                @Override public void onConnectionFailed() { Log.w(T, "connection failed"); }
                @Override public void onConnectionSuspended() { Log.w(T, "suspended"); }
            }, hints);
            browser.connect();
        } else if (ctl != null) run(cmd);
        return START_NOT_STICKY;
    }

    void run(String cmd) {
        if (cmd == null) cmd = "dump";
        MediaController.TransportControls tc = ctl.getTransportControls();
        if (cmd.equals("play")) tc.play();
        else if (cmd.equals("pause")) tc.pause();
        else if (cmd.equals("next")) tc.skipToNext();
        else if (cmd.equals("prev")) tc.skipToPrevious();
        else if (cmd.startsWith("custom:")) tc.sendCustomAction(cmd.substring(7), null);
        else if (cmd.startsWith("skipq:")) tc.skipToQueueItem(Long.parseLong(cmd.substring(6)));
        else if (cmd.startsWith("children:")) {
            final String pid = cmd.substring(9).isEmpty() ? browser.getRoot() : cmd.substring(9);
            browser.subscribe(pid, new MediaBrowser.SubscriptionCallback() {
                @Override public void onChildrenLoaded(String p, List<MediaBrowser.MediaItem> kids) {
                    Log.i(T, "children of " + p + ": " + kids.size());
                    for (MediaBrowser.MediaItem k : kids) Log.i(T, "  " + (k.isBrowsable() ? "[dir] " : "[play] ") + desc(k.getDescription()));
                }
                @Override public void onError(String p) { Log.w(T, "children error " + p); }
            });
        } else if (cmd.equals("disconnect")) { browser.disconnect(); browser = null; stopSelf(); return; }
        if (cmd.equals("art")) {
            MediaMetadata md = ctl.getMetadata();
            String u = md == null ? null : md.getString(MediaMetadata.METADATA_KEY_ALBUM_ART_URI);
            if (u == null && md != null) u = md.getString(MediaMetadata.METADATA_KEY_ART_URI);
            if (u == null && md != null) u = md.getString(MediaMetadata.METADATA_KEY_DISPLAY_ICON_URI);
            try (java.io.InputStream in = getContentResolver().openInputStream(android.net.Uri.parse(u))) {
                byte[] b = in.readAllBytes();
                Log.i(T, "art " + u + " -> " + b.length + " bytes");
            } catch (Exception e) { Log.w(T, "art " + u + " failed: " + e); }
        }
        // give the state a moment to change, then dump
        new android.os.Handler(getMainLooper()).postDelayed(new Runnable() { public void run() { dump(); } }, 800);
    }

    static String desc(MediaDescription d) {
        return "id=" + d.getMediaId() + " title=" + d.getTitle() + " sub=" + d.getSubtitle() + " icon=" + d.getIconUri() + " extras=" + d.getExtras();
    }

    void dump() {
        PlaybackState s = ctl.getPlaybackState();
        Log.i(T, "STATE " + s);
        if (s != null) {
            Log.i(T, "  extras=" + s.getExtras());
            for (PlaybackState.CustomAction a : s.getCustomActions()) Log.i(T, "  custom " + a.getAction() + " '" + a.getName() + "' extras=" + a.getExtras());
        }
        MediaMetadata m = ctl.getMetadata();
        if (m != null) {
            for (String k : m.keySet()) {
                Object v = m.getString(k);
                if (v == null) v = m.getLong(k);
                Log.i(T, "  md " + k + "=" + v);
            }
            Log.i(T, "  md.desc " + desc(m.getDescription()));
        } else Log.i(T, "  no metadata");
        List<android.media.session.MediaSession.QueueItem> items = ctl.getQueue();
        Log.i(T, "QUEUE " + (items == null ? "null" : items.size()) + " title=" + ctl.getQueueTitle());
        if (items != null) for (int i = 0; i < Math.min(items.size(), 4); i++) Log.i(T, "  q" + i + " id=" + items.get(i).getQueueId() + " " + desc(items.get(i).getDescription()));
        Log.i(T, "  sessionExtras=" + ctl.getExtras());
    }

}
