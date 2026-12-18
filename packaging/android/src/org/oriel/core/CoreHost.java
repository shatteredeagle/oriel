// SPDX-License-Identifier: MIT
package org.oriel.core;

import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.ServiceConnection;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.os.SystemClock;
import android.util.Log;

import org.json.JSONObject;

import java.io.File;
import java.io.FileInputStream;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;

/**
 * Java face of the headless core (docs/mobile/android-design.md sections 7 and 15). The playback service (and any
 * other component) calls {@link #ensureStarted(Context)} before it needs the C++ core; the call is idempotent, cheap
 * once the core is up, and never blocks the caller. Native code reports through {@link #onNativeReady}.
 *
 * States: STOPPED (no service) -> STARTING (service created, native main() running) -> READY (core constructed and
 * its event loop running) or FAILED (message in {@link #failure()}). A service restart goes back to STARTING.
 */
public final class CoreHost {
    static final String TAG = "OrielCore";

    public enum State { STOPPED, STARTING, READY, FAILED }

    public interface Listener {
        /** The core is constructed and its event loop is running. Called on the main thread. */
        void onCoreReady();
        /** The core could not start. Called on the main thread. */
        void onCoreFailed(String reason);
    }

    private static final Object LOCK = new Object();
    private static final Handler MAIN = new Handler(Looper.getMainLooper());
    private static final List<Listener> LISTENERS = new ArrayList<>();
    private static State state = State.STOPPED;
    private static String failure = "";
    private static long startedAt;          // elapsedRealtime when ensureStarted first asked
    private static long readyAfterMs = -1;  // from the first ensureStarted of this boot to READY
    private static ServiceConnection keepAlive;

    private CoreHost() {}

    /**
     * Makes sure the core service runs. Safe to call from any thread, from a service started by a media button or a
     * browse bind (no Activity needed). Returns true when the core is already READY.
     */
    public static boolean ensureStarted(Context ctx) {
        final Context app = ctx.getApplicationContext();
        synchronized (LOCK) {
            if (state == State.READY) return true;
            if (state == State.STARTING) return false;
            state = State.STARTING;
            failure = "";
            startedAt = SystemClock.elapsedRealtime();
            readyAfterMs = -1;
        }
        Intent i = new Intent(app, OrielQtService.class);
        boolean started = false;
        try {
            started = app.startService(i) != null;
        } catch (RuntimeException e) {
            // Background start not allowed (no foreground component in this process yet): a bind is still permitted
            // for a caller that holds a media session, and keeps the service created.
            Log.w(TAG, "startService refused (" + e.getClass().getSimpleName() + "), binding instead");
        }
        // A bind keeps the service (and so the process) up for as long as the caller's process lives.
        ServiceConnection c = new ServiceConnection() {
            @Override public void onServiceConnected(ComponentName n, IBinder b) { }
            @Override public void onServiceDisconnected(ComponentName n) { }
        };
        boolean bound = false;
        try { bound = app.bindService(i, c, Context.BIND_AUTO_CREATE); } catch (RuntimeException e) { Log.w(TAG, "bindService failed: " + e); }
        synchronized (LOCK) {
            if (bound) keepAlive = c;
        }
        if (!started && !bound) onNativeReady(false, "the core service could not be started or bound");
        return false;
    }

    public static State state() { synchronized (LOCK) { return state; } }
    public static boolean isReady() { return state() == State.READY; }
    public static String failure() { synchronized (LOCK) { return failure; } }
    /** Milliseconds from the first ensureStarted of this boot until READY, or -1. */
    public static long readyAfterMs() { synchronized (LOCK) { return readyAfterMs; } }

    /** Registers a listener; when the core is already READY or FAILED it is called at once (on the main thread). */
    public static void addListener(Listener l) {
        State s; String f;
        synchronized (LOCK) { LISTENERS.add(l); s = state; f = failure; }
        if (s == State.READY) MAIN.post(l::onCoreReady);
        else if (s == State.FAILED) MAIN.post(() -> l.onCoreFailed(f));
    }

    public static void removeListener(Listener l) { synchronized (LOCK) { LISTENERS.remove(l); } }

    /** Blocks until READY (true) or FAILED / timeout (false). Never call on the main thread. */
    public static boolean awaitReady(long timeoutMs) {
        long end = SystemClock.elapsedRealtime() + timeoutMs;
        synchronized (LOCK) {
            while (state == State.STARTING || state == State.STOPPED) {
                long left = end - SystemClock.elapsedRealtime();
                if (left <= 0) return false;
                try { LOCK.wait(left); } catch (InterruptedException e) { return false; }
            }
            return state == State.READY;
        }
    }

    /**
     * The last book played, read straight from disk: it works before the core is ready (cold start from a media
     * button) and with no native code. Null when nothing was ever played. Sources, newest wins: lastplayed.json
     * (written by the core on pause, every 15 s while playing and at shutdown) and the audio position queue.
     */
    public static LastPlayed lastPlayed(Context ctx) {
        File dir = dataDir(ctx);
        LastPlayed best = null;
        try {
            File f = new File(dir, "lastplayed.json");
            if (f.isFile()) {
                JSONObject o = new JSONObject(read(f));
                best = new LastPlayed(o.optString("bookId"), o.optString("title"), o.optString("author"),
                        o.optDouble("positionSec", 0), o.optDouble("durationSec", 0), (long) o.optDouble("savedAt", 0));
                if (best.bookId.isEmpty()) best = null;
            }
        } catch (Exception e) { Log.w(TAG, "lastplayed.json unreadable: " + e.getClass().getSimpleName()); }
        try {
            File f = new File(new File(dir, "downloads"), "audio-positions.json");
            if (f.isFile()) {
                org.json.JSONArray a = new JSONObject(read(f)).optJSONArray("positions");
                for (int i = 0; a != null && i < a.length(); i++) {
                    JSONObject o = a.getJSONObject(i);
                    long saved = (long) o.optDouble("savedAt", 0);
                    if (best == null || saved > best.savedAtMs)
                        best = new LastPlayed(o.optString("id"), o.optString("title"), o.optString("author"),
                                o.optDouble("pos", 0), o.optDouble("dur", 0), saved);
                }
            }
        } catch (Exception e) { Log.w(TAG, "audio-positions.json unreadable: " + e.getClass().getSimpleName()); }
        return best;
    }

    /** The app-private directory the core uses for its state (settings, catalog, snapshot, pending stores). */
    public static File dataDir(Context ctx) { return ctx.getApplicationContext().getFilesDir(); }

    public static final class LastPlayed {
        public final String bookId, title, author;
        public final double positionSec, durationSec;
        public final long savedAtMs;
        LastPlayed(String id, String t, String a, double p, double d, long s) { bookId = id; title = t; author = a; positionSec = p; durationSec = d; savedAtMs = s; }
        @Override public String toString() { return "LastPlayed{" + bookId + " " + (long) positionSec + "/" + (long) durationSec + "s}"; }
    }

    // ---- called by OrielQtService and by native code (core_host.cpp) ----

    static void onServiceCreated() {
        synchronized (LOCK) {
            if (state != State.STARTING) { state = State.STARTING; failure = ""; startedAt = SystemClock.elapsedRealtime(); readyAfterMs = -1; }
        }
    }

    static void onServiceDestroyed() {
        synchronized (LOCK) { state = State.STOPPED; keepAlive = null; LOCK.notifyAll(); }
    }

    /** Called from the Qt thread (JNI) once the OrielCore exists and the event loop runs, or when startCore failed. */
    @SuppressWarnings("unused")
    public static void onNativeReady(boolean ok, String message) {
        final List<Listener> ls;
        synchronized (LOCK) {
            state = ok ? State.READY : State.FAILED;
            failure = ok ? "" : String.valueOf(message);
            if (ok) readyAfterMs = SystemClock.elapsedRealtime() - startedAt;
            ls = new ArrayList<>(LISTENERS);
            LOCK.notifyAll();
        }
        Log.i(TAG, ok ? "core READY after " + readyAfterMs + " ms" : "core FAILED: " + message);
        for (Listener l : ls) MAIN.post(() -> { if (ok) l.onCoreReady(); else l.onCoreFailed(message); });
    }

    private static String read(File f) throws Exception {
        try (FileInputStream in = new FileInputStream(f)) { return new String(in.readAllBytes(), StandardCharsets.UTF_8); }
    }
}
