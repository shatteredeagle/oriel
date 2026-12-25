// SPDX-License-Identifier: MIT
// THROWAWAY A0 spike: QtService.onCreate() blocks the Java main thread until Qt's main() returns (ANR after 20 s,
// and every other Java component in the process freezes). Experiment: run the blocking super.onCreate() off the
// main thread so a Media3 service can share the process.
package org.orielspike;

import android.util.Log;
import org.qtproject.qt.android.QtServiceBase;

public class SpikeQtService extends QtServiceBase {
    private void qtCreate() { super.onCreate(); }

    @Override public void onCreate() {
        Log.i("ORIELSPIKE", "SpikeQtService.onCreate on thread " + Thread.currentThread().getName());
        android.app.NotificationManager nm = getSystemService(android.app.NotificationManager.class);
        nm.createNotificationChannel(new android.app.NotificationChannel("spike", "Spike", android.app.NotificationManager.IMPORTANCE_LOW));
        android.app.Notification n = new android.app.Notification.Builder(this, "spike")
            .setSmallIcon(android.R.drawable.ic_media_play).setContentTitle("A0 spike core").build();
        startForeground(2, n, android.content.pm.ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK);
        Thread t = new Thread(new Runnable() { public void run() {
            Log.i("ORIELSPIKE", "calling QtServiceBase.onCreate off the main thread");
            qtCreate();
            Log.i("ORIELSPIKE", "QtServiceBase.onCreate returned");
        } }, "qt-service-boot");
        t.start();
    }
}
