// SPDX-License-Identifier: MIT
package org.oriel.core;

import android.content.Intent;
import android.os.Binder;
import android.os.IBinder;
import android.util.Log;

import org.qtproject.qt.android.QtServiceBase;

/**
 * The headless Qt service: hosts the one OrielCore of the app in its own process (":core", shared with the Media3
 * PlaybackService). No Activity, no QtQuick. Started and kept alive by {@link CoreHost#ensureStarted}.
 *
 * A0 finding (docs/mobile/a0-results.md): Qt 6.12's QtServiceBase.onCreate() does not return until Qt's native main()
 * returns, i.e. never for a service that runs an event loop. Called on the Java main thread that freezes every other
 * component in the process (the Media3 service, binders, broadcasts) and ends in an ANR after 20 s. The workaround:
 * run super.onCreate() on its own thread. It is proven on a real device (A0) and covered by the regression test
 * tools/android-harness/a2-harness/service-ready-test.sh, which fails if the core is not ready within a deadline or the main thread
 * stops answering.
 *
 * This service does not call startForeground(): the playback service (Media3) owns the foreground notification while
 * playing, and the process stays alive through it. When nothing plays Android may reclaim the process; the next
 * media button, browse bind or launch calls ensureStarted again and the core restores the last book without playing.
 */
public class CoreService extends QtServiceBase {
    static final String TAG = "OrielCore";

    private final IBinder binder = new Binder();
    private Thread bootThread;

    private void qtCreate() { super.onCreate(); }

    @Override
    public void onCreate() {
        Log.i(TAG, "CoreService.onCreate on " + Thread.currentThread().getName() + ", booting Qt on its own thread");
        CoreHost.onServiceCreated();
        bootThread = new Thread(() -> {
            try {
                qtCreate();   // blocks until native main() returns
                Log.i(TAG, "QtServiceBase.onCreate returned (native main() finished)");
            } catch (Throwable t) {
                Log.e(TAG, "Qt service boot failed: " + t);
                CoreHost.onNativeReady(false, "Qt boot failed: " + t.getClass().getSimpleName());
            }
        }, "oriel-qt-boot");
        bootThread.start();
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        return START_NOT_STICKY;   // a restart without a caller would only boot Qt for nothing
    }

    @Override
    public IBinder onBind(Intent intent) { return binder; }

    @Override
    public void onTaskRemoved(Intent rootIntent) {
        // Swipe-away of the UI task: the core keeps running (design section 5.6). Nothing to do.
    }

    @Override
    public void onDestroy() {
        CoreHost.onServiceDestroyed();
        super.onDestroy();
    }
}
