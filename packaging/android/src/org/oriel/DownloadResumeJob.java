// SPDX-License-Identifier: MIT
package org.oriel;

import android.app.job.JobInfo;
import android.app.job.JobParameters;
import android.app.job.JobScheduler;
import android.app.job.JobService;
import android.content.ComponentName;
import android.content.Context;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import java.io.File;
import java.io.FileInputStream;
import java.nio.charset.StandardCharsets;
import org.oriel.auto.DownloadLogic;
import org.oriel.core.CoreHost;

/**
 * Brings the core back when downloads are waiting and a suitable network is up: after a reboot (the job is persisted), after
 * the process was killed, after the dataSync time limit, after a network loss longer than the manager's own retries. It is
 * scheduled while the queue has work and cancelled when it is empty. With "Wi-Fi only" on it requires an unmetered network, so
 * it never wakes the phone for nothing on mobile data. While it runs it calls CoreHost.ensureStarted (the core resumes its
 * queue by itself at start) and holds until the queue file shows no work or ten minutes pass.
 */
public final class DownloadResumeJob extends JobService {
    private static final String TAG = "OrielDlJob";
    private static final int JOB_ID = 4712;
    private static final long CHECK_MS = 5000, MAX_MS = 10 * 60 * 1000;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private Runnable poll;

    static boolean hasWork(Context ctx) {
        File f = new File(new File(CoreHost.dataDir(ctx), "downloads"), "index.json");
        if (!f.isFile()) return false;
        try (FileInputStream in = new FileInputStream(f)) {
            return DownloadLogic.hasWork(new String(org.oriel.core.Streams.readAll(in), StandardCharsets.UTF_8));
        } catch (Exception e) { return false; }
    }

    static void schedule(Context ctx, boolean wifiOnly) {
        JobScheduler js = ctx.getSystemService(JobScheduler.class);
        if (js == null) return;
        int type = wifiOnly ? JobInfo.NETWORK_TYPE_UNMETERED : JobInfo.NETWORK_TYPE_ANY;
        JobInfo cur = js.getPendingJob(JOB_ID);
        if (cur != null && hasCap(cur, android.net.NetworkCapabilities.NET_CAPABILITY_NOT_METERED) == wifiOnly) return;   // rescheduling would cancel a running job
        JobInfo job = new JobInfo.Builder(JOB_ID, new ComponentName(ctx, DownloadResumeJob.class))
            .setRequiredNetworkType(type).setPersisted(true)
            .setBackoffCriteria(60_000, JobInfo.BACKOFF_POLICY_EXPONENTIAL).build();
        int r;
        try { r = js.schedule(job); } catch (RuntimeException e) { Log.w(TAG, "schedule: " + e); return; }
        Log.i(TAG, "scheduled (" + (wifiOnly ? "unmetered" : "any network") + "): " + (r == JobScheduler.RESULT_SUCCESS ? "ok" : "refused"));
    }

    private static boolean hasCap(JobInfo j, int cap) {
        // JobInfo exposes the request as a NetworkRequest; the unmetered type adds NOT_METERED.
        return j.getRequiredNetwork() != null && j.getRequiredNetwork().hasCapability(cap);
    }

    static void cancel(Context ctx) {
        JobScheduler js = ctx.getSystemService(JobScheduler.class);
        if (js != null && js.getPendingJob(JOB_ID) != null) { js.cancel(JOB_ID); Log.i(TAG, "cancelled"); }
    }

    @Override public boolean onStartJob(final JobParameters params) {
        if (!hasWork(this)) return false;
        Log.i(TAG, "start: downloads waiting, waking the core");
        CoreHost.ensureStarted(this);
        // A running job may start a foreground service (the system's job exemption): the one place a background wake-up can
        // promote the process, which also lifts Doze's network block for it.
        try { startForegroundService(new android.content.Intent(this, DownloadService.class)); }
        catch (RuntimeException e) { Log.w(TAG, "foreground service refused: " + e); }
        final long t0 = System.currentTimeMillis();
        poll = new Runnable() {
            @Override public void run() {
                if (!hasWork(DownloadResumeJob.this)) { Log.i(TAG, "queue empty"); jobFinished(params, false); return; }
                if (System.currentTimeMillis() - t0 > MAX_MS) { Log.i(TAG, "giving up for now"); jobFinished(params, true); return; }
                CoreHost.ensureStarted(DownloadResumeJob.this);
                handler.postDelayed(this, CHECK_MS);
            }
        };
        handler.postDelayed(poll, CHECK_MS);
        return true;
    }

    @Override public boolean onStopJob(JobParameters params) {
        if (poll != null) handler.removeCallbacks(poll);
        return true;
    }
}
