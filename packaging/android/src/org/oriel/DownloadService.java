// SPDX-License-Identifier: MIT
package org.oriel;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.os.Build;
import android.os.IBinder;
import android.util.Log;
import org.oriel.auto.DownloadLogic;

/**
 * Foreground service (type dataSync) that keeps the :core process, and with it the C++ DownloadManager, alive while books
 * download with nothing playing and the app swiped away (design 6). It does no I/O: the C++ core pushes its state in through
 * {@link #update} (a few calls a second at most) and this class turns it into a progress notification with Pause and Cancel
 * actions. The service runs while at least one book is queued or downloading, including the "waiting for Wi-Fi" state, so the
 * process is not frozen when the network comes back; when the queue is empty it stops itself. If the system refuses a
 * background start (Android 12+ rules) or the user denied notifications the downloads simply run for as long as the process
 * lives, and {@link DownloadResumeJob} brings the core back when a suitable network is up.
 */
public final class DownloadService extends Service {
    private static final String TAG = "OrielDownloads";
    static final String CH_PROGRESS = "downloads", CH_RESULT = "download_results";
    static final int ID_PROGRESS = 4720;
    static final String ACT_PAUSE = "org.oriel.DL_PAUSE", ACT_CANCEL = "org.oriel.DL_CANCEL";
    private static final int CMD_PAUSE_ALL = 0, CMD_CANCEL_ALL = 1;

    private static volatile DownloadService instance;
    private static volatile boolean wanted;  // a start was requested and no stop since: a late onStartCommand must stop at once when false
    private android.os.PowerManager.WakeLock wake;   // held while the service runs: transfers with the screen off (R3P-17)
    private static Notification last;       // the newest progress notification, shown when the service (re)starts

    private static native void nativeCommand(int cmd);

    private static int res(Context c, String type, String name) { return c.getResources().getIdentifier(name, type, c.getPackageName()); }

    private static void ensureChannels(Context c) {
        NotificationManager nm = c.getSystemService(NotificationManager.class);
        NotificationChannel p = new NotificationChannel(CH_PROGRESS, c.getString(res(c, "string", "oriel_downloads_channel")), NotificationManager.IMPORTANCE_LOW);
        p.setShowBadge(false);
        nm.createNotificationChannel(p);
        nm.createNotificationChannel(new NotificationChannel(CH_RESULT, c.getString(res(c, "string", "oriel_downloads_done_channel")), NotificationManager.IMPORTANCE_DEFAULT));
    }

    private static PendingIntent open(Context c) {
        Intent i = c.getPackageManager().getLaunchIntentForPackage(c.getPackageName());
        if (i == null) i = new Intent();
        return PendingIntent.getActivity(c, 0, i, PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT);
    }

    private static PendingIntent action(Context c, String act) {
        Intent i = new Intent(c, DownloadService.class).setAction(act);
        return PendingIntent.getService(c, act.hashCode() & 0xffff, i, PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT);
    }

    static Notification build(Context c, int active, String title, int pct, boolean waitingWifi, boolean waitingNet) {
        String head = active > 1 ? c.getString(res(c, "string", "oriel_dl_title_many"), active)
                                 : c.getString(res(c, "string", "oriel_dl_title_one"), title);
        Notification.Builder b = new Notification.Builder(c, CH_PROGRESS)
            .setSmallIcon(res(c, "drawable", "ic_oriel_notification"))
            .setContentTitle(head)
            .setOngoing(true).setOnlyAlertOnce(true).setShowWhen(false)
            .setCategory(Notification.CATEGORY_PROGRESS)
            .setContentIntent(open(c));
        if (android.os.Build.VERSION.SDK_INT >= 31) {   // API 31; minSdk is 28
            try { b.setForegroundServiceBehavior(Notification.FOREGROUND_SERVICE_IMMEDIATE); } catch (Throwable t) { /* cosmetic only */ }
        }
        if (waitingWifi) b.setContentText(c.getString(res(c, "string", "oriel_dl_waiting_wifi")));
        else if (waitingNet) b.setContentText(c.getString(res(c, "string", "oriel_dl_waiting_net")));
        else { b.setContentText(c.getString(res(c, "string", "oriel_dl_progress"), pct)); b.setProgress(100, pct, false); }
        b.addAction(new Notification.Action.Builder(null, c.getString(res(c, "string", "oriel_dl_pause")), action(c, ACT_PAUSE)).build());
        b.addAction(new Notification.Action.Builder(null, c.getString(res(c, "string", "oriel_dl_cancel")), action(c, ACT_CANCEL)).build());
        return b.build();
    }

    /**
     * Called by the C++ core (JNI) whenever the queue state changes, throttled there. `active` is the number of queued and
     * downloading books; 0 stops the service. Safe from any thread.
     */
    public static void update(Context ctx, int active, String title, int pct, boolean waitingWifi, boolean waitingNet, boolean wifiOnly) {
        Context app = ctx.getApplicationContext();
        try {
            if (active <= 0) {
                wanted = false;
                DownloadResumeJob.cancel(app);
                last = null;
                DownloadService s = instance;
                if (s != null) s.finish();
                return;
            }
            DownloadResumeJob.schedule(app, wifiOnly);
            if (waitingWifi) {
                // Held for Wi-Fi: nothing transfers, so no foreground service; the resume job (unmetered constraint) brings it back.
                wanted = false;
                last = null;
                DownloadService s = instance;
                if (s != null) s.finish();
                return;
            }
            wanted = true;
            ensureChannels(app);
            last = build(app, active, title, DownloadLogic.percent(pct / 100.0), waitingWifi, waitingNet);
            DownloadService s = instance;
            if (s != null) {
                s.show(last);
            } else {
                app.startForegroundService(new Intent(app, DownloadService.class));
            }
        } catch (RuntimeException e) {
            // ForegroundServiceStartNotAllowedException and friends: no foreground service now, the downloads still run while
            // the process lives; the resume job restarts the core later.
            Log.w(TAG, "foreground service not started: " + e);
        }
    }

    /** A finished or failed book: a normal notification that stays until dismissed. */
    public static void result(Context ctx, boolean ok, String title, String message) {
        try {
            Context app = ctx.getApplicationContext();
            ensureChannels(app);
            Notification.Builder b = new Notification.Builder(app, CH_RESULT)
                .setSmallIcon(res(app, "drawable", "ic_oriel_notification"))
                .setContentTitle(ok ? app.getString(res(app, "string", "oriel_dl_done"), title) : app.getString(res(app, "string", "oriel_dl_failed"), message))
                .setContentText(ok ? app.getString(res(app, "string", "oriel_dl_done_text")) : title)
                .setAutoCancel(true).setContentIntent(open(app)).setCategory(ok ? Notification.CATEGORY_STATUS : Notification.CATEGORY_ERROR);
            app.getSystemService(NotificationManager.class).notify(4800 + (title.hashCode() & 0x7ff), b.build());
        } catch (RuntimeException e) { Log.w(TAG, "result notification: " + e); }
    }

    private void show(Notification n) {
        try { getSystemService(NotificationManager.class).notify(ID_PROGRESS, n); } catch (RuntimeException e) { Log.w(TAG, "notify: " + e); }
    }

    private void finish() {
        try { if (wake != null && wake.isHeld()) wake.release(); } catch (RuntimeException e) { /* already released */ }
        stopForeground(STOP_FOREGROUND_REMOVE);
        stopSelf();
    }

    @Override public int onStartCommand(Intent intent, int flags, int startId) {
        instance = this;
        if (wake == null) {
            try {
                android.os.PowerManager pm = getSystemService(android.os.PowerManager.class);
                if (pm != null) { wake = pm.newWakeLock(android.os.PowerManager.PARTIAL_WAKE_LOCK, "oriel:downloads"); wake.setReferenceCounted(false); }
            } catch (RuntimeException e) { Log.w(TAG, "wake lock: " + e); }
        }
        try { if (wake != null && !wake.isHeld()) wake.acquire(6 * 60 * 60 * 1000L); } catch (RuntimeException e) { Log.w(TAG, "wake lock: " + e); }
        String act = intent == null ? null : intent.getAction();
        if (ACT_PAUSE.equals(act) || ACT_CANCEL.equals(act)) {
            try { nativeCommand(ACT_PAUSE.equals(act) ? CMD_PAUSE_ALL : CMD_CANCEL_ALL); }
            catch (UnsatisfiedLinkError e) { Log.w(TAG, "core not running, action dropped"); }
        }
        Notification n = last;
        if (n == null) {   // restarted by the system, or the action raced the queue: a neutral one until the core pushes state
            ensureChannels(this);
            n = build(this, 1, "", 0, false, true);
        }
        try {
            if (Build.VERSION.SDK_INT >= 29) startForeground(ID_PROGRESS, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_DATA_SYNC);
            else startForeground(ID_PROGRESS, n);
        } catch (RuntimeException e) {
            Log.w(TAG, "startForeground refused: " + e);
            stopSelf();
            return START_NOT_STICKY;
        }
        if (!wanted) { finish(); return START_NOT_STICKY; }   // the queue emptied before this start ran: a foreground start must still be answered with startForeground, then stop
        CoreHostBridge.ensure(this);
        return START_NOT_STICKY;
    }

    /** Android 15: a dataSync service may run about six hours in 24. The system calls this, then expects a stop. */
    @Override public void onTimeout(int startId, int fgsType) {
        Log.w(TAG, "dataSync time limit reached, stopping; the resume job continues later");
        finish();
    }

    @Override public void onDestroy() {
        try { if (wake != null && wake.isHeld()) wake.release(); } catch (RuntimeException e) { /* already released */ }
        if (instance == this) instance = null;
        super.onDestroy();
    }

    @Override public IBinder onBind(Intent intent) { return null; }
}
