// SPDX-License-Identifier: MIT
// THROWAWAY A2 harness: the Qt 6.12.1 workaround from the A0 spike (QtServiceBase.onCreate blocks the Java main
// thread until Qt's main() returns, so it runs on its own thread). S2 owns the real org.oriel.core.CoreService.
package org.oriel.harness;

import android.content.pm.ServiceInfo;
import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.util.Log;
import org.qtproject.qt.android.QtServiceBase;

public class HarnessQtService extends QtServiceBase {
    private void qtCreate() { super.onCreate(); }

    @Override public void onCreate() {
        NotificationManager nm = getSystemService(NotificationManager.class);
        nm.createNotificationChannel(new NotificationChannel("harness", "Harness core", NotificationManager.IMPORTANCE_LOW));
        Notification n = new Notification.Builder(this, "harness").setSmallIcon(android.R.drawable.ic_media_play).setContentTitle("A2 harness core").build();
        startForeground(2, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK);
        new Thread(new Runnable() { public void run() {
            Log.i("ORIELA2", "booting Qt off the main thread");
            qtCreate();
        } }, "qt-service-boot").start();
    }
}
