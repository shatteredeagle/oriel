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
 * UI needs and Qt cannot do alone: make sure the core service exists, and ask for the notification permission once.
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
        if (ctx instanceof Activity) {
            final Activity a = (Activity) ctx;
            a.runOnUiThread(() -> requestNotifications(a));
        }
    }

    /** Android 13+: ask once. The system dialog does not reappear after "Don't allow" twice; full UX is milestone A4. */
    private static void requestNotifications(Activity a) {
        if (Build.VERSION.SDK_INT < 33) return;
        if (a.checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) == PackageManager.PERMISSION_GRANTED) return;
        Log.i(TAG, "requesting POST_NOTIFICATIONS");
        a.requestPermissions(new String[] { Manifest.permission.POST_NOTIFICATIONS }, 4711);
    }
}
