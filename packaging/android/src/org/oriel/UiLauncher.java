// SPDX-License-Identifier: MIT
package org.oriel;

import android.Manifest;
import android.app.Activity;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.ServiceConnection;
import android.content.pm.PackageManager;
import android.os.Build;
import android.os.IBinder;
import android.util.Log;

import org.oriel.core.CoreService;

/**
 * Called by the Qt UI process (main process, Activity) at start-up, through JNI from main.cpp. It does the two Java things the
 * UI needs and Qt cannot do alone: make sure the core service exists, and (when the UI asks) request the notification permission.
 *
 * Core service: the UI starts it (startService, allowed because the Activity is in the foreground) and also binds to it. The bind
 * is the reason the core is never frozen while a UI is on screen: a process bound by a visible app inherits its priority. When
 * the UI process dies (swipe-away) the bind goes with it; the core then stays alive only through the playback service's
 * foreground state, which is exactly the design (section 5.6): playing keeps it, paused lets Android freeze it.
 */
public final class UiLauncher {
    private static final String TAG = "OrielUi";
    private static ServiceConnection binding;

    private UiLauncher() {}

    public static synchronized void start(final Context ctx) {
        final Context app = ctx.getApplicationContext();
        OrielLog.init(app);
        OrielLog.i(TAG, "UI start: ensure the core service (pid " + android.os.Process.myPid() + ")");
        Intent i = new Intent(app, CoreService.class);
        try { app.startService(i); } catch (RuntimeException e) { Log.w(TAG, "startService(core) refused: " + e); }
        if (binding == null) {
            ServiceConnection c = new ServiceConnection() {
                @Override public void onServiceConnected(ComponentName n, IBinder b) { OrielLog.i(TAG, "bound to the core service"); }
                @Override public void onServiceDisconnected(ComponentName n) { OrielLog.w(TAG, "core service connection lost (the core process died or was killed)"); }
            };
            try {
                if (app.bindService(i, c, Context.BIND_AUTO_CREATE | Context.BIND_IMPORTANT)) binding = c;
            } catch (RuntimeException e) { Log.w(TAG, "bindService(core) failed: " + e); }
        }
    }

    private static final String PREFS = "oriel_ui";
    private static final String KEY_NOTIF_DECLINED = "notifPromptDeclined";   // "Not now" on our explanation
    private static final String KEY_NOTIF_REQUESTS = "notifSystemRequests";   // times the system dialog was really shown
    private static boolean askedThisProcess;                                   // at most one system dialog per app start

    /**
     * Android 13+: true when the UI should explain and then ask for POST_NOTIFICATIONS: not granted, "Not now" was not chosen,
     * the system dialog has been shown fewer than twice (Android refuses a third), and not already this process.
     * "Answered" is no longer saved before the dialog: it is read from the real permission state, so a system "Don't allow"
     * is retried once on a later start and a request that never reached the dialog (no Activity) is not counted. Nothing
     * asks at launch: the UI calls this at the first Play or download, and when it opens while a book plays (R2-18).
     */
    public static boolean needsNotificationPermission(Context ctx) {
        if (Build.VERSION.SDK_INT < 33) return false;
        if (ctx.checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) == PackageManager.PERMISSION_GRANTED) return false;
        android.content.SharedPreferences p = ctx.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
        return !askedThisProcess && !p.getBoolean(KEY_NOTIF_DECLINED, false) && p.getInt(KEY_NOTIF_REQUESTS, 0) < 2;
    }

    /** Notifications from this app are allowed (the permission on 13+, the per-app switch before). False when unknown. */
    public static boolean notificationsEnabled(Context ctx) {
        try {
            android.app.NotificationManager nm = ctx.getSystemService(android.app.NotificationManager.class);
            return nm != null && nm.areNotificationsEnabled();
        } catch (RuntimeException e) { return false; }
    }

    /** The system notification settings page for this app (Settings row). Returns false when it could not be opened. */
    public static boolean openNotificationSettings(Context ctx) {
        try {
            Intent i = new Intent(android.provider.Settings.ACTION_APP_NOTIFICATION_SETTINGS)
                .putExtra(android.provider.Settings.EXTRA_APP_PACKAGE, ctx.getPackageName()).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
            ctx.startActivity(i);
            return true;
        } catch (RuntimeException e) { Log.w(TAG, "notification settings: " + e); return false; }
    }

    /**
     * The user answered our explanation. "Not now" is remembered. "Continue" shows the system dialog; only when it really was
     * requested (an Activity context) the request is counted, and a context that is not an Activity leaves the question open
     * for the next UI start instead of marking it answered.
     */
    public static void answerNotificationPrompt(final Context ctx, final boolean allow) {
        final android.content.SharedPreferences p = ctx.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
        if (!allow) { p.edit().putBoolean(KEY_NOTIF_DECLINED, true).apply(); return; }
        if (!(ctx instanceof Activity)) { Log.w(TAG, "notification permission: context is not an Activity, not asking"); return; }
        final Activity a = (Activity) ctx;
        a.runOnUiThread(() -> {
            if (Build.VERSION.SDK_INT < 33) return;
            Log.i(TAG, "requesting POST_NOTIFICATIONS");
            askedThisProcess = true;
            p.edit().putInt(KEY_NOTIF_REQUESTS, p.getInt(KEY_NOTIF_REQUESTS, 0) + 1).apply();
            a.requestPermissions(new String[] { Manifest.permission.POST_NOTIFICATIONS }, 4711);
        });
    }
}
