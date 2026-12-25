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
import org.oriel.core.CoreHost;

/**
 * Wakes the headless core when listening progress is waiting to upload (design 16.7, a2-results "frozen :core").
 *
 * Problem: positions are written to disk first and uploaded at once when the server is reachable; when it is not, the
 * core retries every 60 s, but once Media3 has left the foreground the system may freeze the :core process and the
 * retry never runs. Fix: when playback stops with a pending upload, PlaybackService schedules this job with a network
 * constraint. When a network is available the system starts it (with a temporary background-start exemption), it
 * calls CoreHost.ensureStarted and keeps the process alive until the upload queue file is empty (checked every 5 s) or
 * 75 seconds pass (one sync attempt; then it asks to be rescheduled with backoff). No WorkManager and no boot receiver: a reboot loses the
 * job, but the core uploads leftovers at its next start anyway, and the file is the source of truth.
 */
public final class PendingSyncJob extends JobService {
    private static final String TAG = "OrielSyncJob";
    private static final int JOB_ID = 4711;
    private static final long CHECK_MS = 5000, MAX_MS = 75 * 1000;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private Runnable poll;

    /** True when a position or listening time still has to be uploaded (a dirty entry in audio-positions.json). */
    public static boolean hasPending(Context ctx) {
        File f = new File(new File(CoreHost.dataDir(ctx), "downloads"), "audio-positions.json");
        if (!f.isFile() || f.length() < 3) return false;
        try (java.io.FileInputStream in = new java.io.FileInputStream(f)) {
            org.json.JSONArray a = new org.json.JSONObject(new String(org.oriel.core.Streams.readAll(in), java.nio.charset.StandardCharsets.UTF_8)).optJSONArray("positions");
            for (int i = 0; a != null && i < a.length(); i++) {
                org.json.JSONObject o = a.getJSONObject(i);
                if (o.optBoolean("dirty") || o.optBoolean("listenedDirty")) return true;   // AudioPendingStore::needsUpload
            }
            return false;
        } catch (Exception e) { return false; }
    }

    public static void schedule(Context ctx) {
        JobScheduler js = ctx.getSystemService(JobScheduler.class);
        if (js == null) return;
        JobInfo job = new JobInfo.Builder(JOB_ID, new ComponentName(ctx, PendingSyncJob.class))
            .setRequiredNetworkType(JobInfo.NETWORK_TYPE_ANY).setBackoffCriteria(60_000, JobInfo.BACKOFF_POLICY_EXPONENTIAL).build();
        int r = js.schedule(job);
        Log.i(TAG, "scheduled: " + (r == JobScheduler.RESULT_SUCCESS ? "ok" : "refused"));
    }

    public static void cancel(Context ctx) {
        JobScheduler js = ctx.getSystemService(JobScheduler.class);
        if (js != null) js.cancel(JOB_ID);
    }

    @Override public boolean onStartJob(final JobParameters params) {
        if (!hasPending(this)) return false;
        Log.i(TAG, "start: pending uploads, waking the core");
        CoreHost.ensureStarted(this);
        final long t0 = System.currentTimeMillis();
        poll = new Runnable() {
            @Override public void run() {
                if (!hasPending(PendingSyncJob.this)) { Log.i(TAG, "queue empty"); jobFinished(params, false); return; }
                if (System.currentTimeMillis() - t0 > MAX_MS) { Log.i(TAG, "giving up for now"); jobFinished(params, true); return; }
                CoreHost.ensureStarted(PendingSyncJob.this);
                handler.postDelayed(this, CHECK_MS);
            }
        };
        handler.postDelayed(poll, CHECK_MS);
        return true;
    }

    @Override public boolean onStopJob(JobParameters params) {
        if (poll != null) handler.removeCallbacks(poll);
        return true;   // the network went away: try again later
    }
}
