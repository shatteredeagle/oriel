// SPDX-License-Identifier: MIT
package org.oriel;

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.database.Cursor;
import android.net.Uri;
import android.util.Log;

/**
 * Whether the phone is projecting to a car (Android Auto) right now, without the Car App Library. The library's
 * CarConnection is a thin wrapper over a content provider of the Android Auto host; this class reads the same provider
 * (authority androidx.car.app.connection, column CarConnectionState, values 0 not connected, 1 native/AAOS, 2 projection)
 * and listens for the same broadcast (androidx.car.app.connection.action.CAR_CONNECTION_UPDATED). No Google dependency,
 * and if the provider is missing (no Android Auto installed) the answer is "not connected". Informational: nothing in the
 * app depends on it for correctness; the service behaves the same in and out of the car (design 16.7).
 */
public final class CarState {
    public static final int NOT_CONNECTED = 0, NATIVE = 1, PROJECTION = 2, UNKNOWN = -1;
    private static final String TAG = "OrielCar";
    private static final String AUTHORITY = "androidx.car.app.connection";
    private static final String ACTION = "androidx.car.app.connection.action.CAR_CONNECTION_UPDATED";
    private static final String COLUMN = "CarConnectionState";
    private static volatile int last = UNKNOWN;
    private static BroadcastReceiver receiver;

    private CarState() {}

    /** Reads the current state (a quick local provider query; call off the main thread when in doubt). */
    public static int query(Context ctx) {
        try (Cursor c = ctx.getContentResolver().query(new Uri.Builder().scheme("content").authority(AUTHORITY).build(),
                new String[] {COLUMN}, null, null, null)) {
            if (c == null || !c.moveToFirst()) return last = NOT_CONNECTED;
            int i = c.getColumnIndex(COLUMN);
            return last = i < 0 ? NOT_CONNECTED : c.getInt(i);
        } catch (RuntimeException e) {
            OrielLog.i(TAG, "no car host provider: " + e.getClass().getSimpleName());
            return last = NOT_CONNECTED;
        }
    }

    /** The last value read or broadcast (UNKNOWN before the first read). */
    public static int last() { return last; }
    public static boolean isConnected() { return last == PROJECTION || last == NATIVE; }

    /** Starts following connection changes; idempotent. Logs the changes. */
    public static synchronized void start(final Context ctx) {
        if (receiver != null) return;
        final Context app = ctx.getApplicationContext();
        receiver = new BroadcastReceiver() {
            @Override public void onReceive(Context c, Intent i) {
                final int now = query(app);
                OrielLog.i(TAG, "car connection now " + now + " (0 none, 1 native, 2 projection)");
                if (now == PROJECTION || now == NATIVE) notifyCore();
            }
        };
        try {
            app.registerReceiver(receiver, new IntentFilter(ACTION), Context.RECEIVER_EXPORTED);
        } catch (RuntimeException e) { OrielLog.w(TAG, "register failed: " + e); receiver = null; }
        final int first = query(app);
        OrielLog.i(TAG, "car connection " + first);
        if (first == PROJECTION || first == NATIVE) notifyCore();
    }

    /** Tells the C++ core a car is here (pull the other devices' positions). Off the receiver's thread: the core may still be booting. */
    private static void notifyCore() {
        new Thread(() -> org.oriel.auto.CoreBridge.carConnected(), "oriel-car-sync").start();
    }

    public static synchronized void stop(Context ctx) {
        if (receiver == null) return;
        try { ctx.getApplicationContext().unregisterReceiver(receiver); } catch (RuntimeException e) { /* gone */ }
        receiver = null;
    }
}
