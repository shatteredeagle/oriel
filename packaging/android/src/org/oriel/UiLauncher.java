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
    private static final String KEY_NOTIF_ANSWERED = "notifPromptAnswered";

    /**
     * Android 13+: true when the UI should explain and then ask for POST_NOTIFICATIONS (not granted, and the user has not
     * answered our explanation yet). Nothing asks at launch: the UI calls this at the first Play or download (review U6).
     */
    public static boolean needsNotificationPermission(Context ctx) {
        if (Build.VERSION.SDK_INT < 33) return false;
        if (ctx.checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) == PackageManager.PERMISSION_GRANTED) return false;
        return !ctx.getSharedPreferences(PREFS, Context.MODE_PRIVATE).getBoolean(KEY_NOTIF_ANSWERED, false);
    }

    /** The user answered the explanation: remember it (asked once per install); on allow, show the system dialog. */
    public static void answerNotificationPrompt(final Context ctx, final boolean allow) {
        ctx.getSharedPreferences(PREFS, Context.MODE_PRIVATE).edit().putBoolean(KEY_NOTIF_ANSWERED, true).apply();
        if (!allow || !(ctx instanceof Activity)) return;
        final Activity a = (Activity) ctx;
        a.runOnUiThread(() -> {
            if (Build.VERSION.SDK_INT < 33) return;
            Log.i(TAG, "requesting POST_NOTIFICATIONS");
            a.requestPermissions(new String[] { Manifest.permission.POST_NOTIFICATIONS }, 4711);
        });
    }
}
