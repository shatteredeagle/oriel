// SPDX-License-Identifier: MIT
package org.oriel;

import android.util.Log;

/**
 * Java to C++ calls (JNI natives, registered by src/audio/platform/android/jni_bridge.cpp when the Qt
 * core boots). The service can start before the core has loaded its library (Android Auto, a headset
 * button): until the core calls markReady() nothing is forwarded, except that one pending play
 * request is remembered and replayed.
 */
public final class NativeBridge {
    private static final String TAG = "OrielNative";

    // Command codes, keep in sync with jni_bridge.h.
    public static final int CMD_PLAY = 0, CMD_PAUSE = 1, CMD_TOGGLE = 2, CMD_STOP = 3, CMD_NEXT = 4,
        CMD_PREVIOUS = 5, CMD_SEEK_TO = 6, CMD_SEEK_BY = 7,
        CMD_SET_RATE = 8, CMD_SLEEP = 9 /* arg: minutes, -1 end of chapter, 0 off */, CMD_BOOKMARK = 10;
    // System pause reasons, keep in sync with jni_bridge.h.
    public static final int PAUSE_FOCUS_LOSS = 1, PAUSE_BECOMING_NOISY = 2, PAUSE_OTHER = 3;

    private static volatile boolean ready;
    private static volatile boolean pendingPlay;

    private NativeBridge() {}

    private static native void nativePosition(long ms, int gen);
    private static native void nativeFinished(int gen);
    private static native void nativeBuffering(boolean buffering);
    private static native void nativeError(String message);
    private static native void nativeSystemPause(int reason);
    private static native void nativeCommand(int cmd, double arg);
    private static native void nativePing(long seq);

    // Round trip Java -> Qt thread -> Java (diagnostics): proves the Qt event loop of the core is running.
    private static volatile long pingSeq, pongSeq, pingSentMs, lastRttMs = -1;

    /** Asks the Qt thread to answer; the answer arrives in pong(). Called by the 10 s heartbeat. */
    static void sendPing() {
        if (!ready) return;
        pingSeq++;
        pingSentMs = android.os.SystemClock.elapsedRealtime();
        try { nativePing(pingSeq); } catch (UnsatisfiedLinkError e) { lost(e); }
    }

    /** Called by C++ on the Qt thread. */
    public static void pong(long seq) {
        pongSeq = seq;
        lastRttMs = android.os.SystemClock.elapsedRealtime() - pingSentMs;
    }

    /** One word for the log: "ok 3ms", "NO REPLY 12000ms" (the Qt thread is blocked or the process frozen), "not-ready". */
    static String pingStatus() {
        if (!ready) return "native-not-ready";
        if (pingSeq == 0) return "no-ping-yet";
        if (pongSeq == pingSeq) return "ok " + lastRttMs + "ms";
        return "NO REPLY " + (android.os.SystemClock.elapsedRealtime() - pingSentMs) + "ms";
    }

    /** Called by C++ once the natives are registered. */
    public static void markReady() {
        ready = true;
        OrielLog.i(TAG, "native side ready");
        // The remembered Play is NOT replayed here: nothing listens to the relay yet (the media session connects later), and a
        // queued signal without a receiver is dropped. replayPendingPlay() runs once the session is connected (R3P-9).
    }

    /** Called by C++ once the media session listens to the relay: delivers a Play that came before the core was up. */
    public static void replayPendingPlay() {
        if (pendingPlay) {
            pendingPlay = false;
            command(CMD_PLAY, 0);
        }
    }

    /** Called by C++ when the core shuts down. */
    public static void markGone() { ready = false; }

    public static boolean isReady() { return ready; }

    static void position(long ms) { if (ready) try { nativePosition(ms, PlayerBridge.reportGen); } catch (UnsatisfiedLinkError e) { lost(e); } }
    static void finished() { if (ready) try { nativeFinished(PlayerBridge.reportGen); } catch (UnsatisfiedLinkError e) { lost(e); } }
    static void buffering(boolean b) { if (ready) try { nativeBuffering(b); } catch (UnsatisfiedLinkError e) { lost(e); } }
    static void error(String m) { if (ready) try { nativeError(m); } catch (UnsatisfiedLinkError e) { lost(e); } }
    static void systemPause(int reason) { OrielLog.w(TAG, "system pause reason=" + reason + " (1 focus loss, 2 becoming noisy, 3 other) -> core"); if (ready) try { nativeSystemPause(reason); } catch (UnsatisfiedLinkError e) { lost(e); } }

    static void command(int cmd, double arg) {
        if (!ready) {
            OrielLog.w(TAG, "core not ready, command " + cmd + (cmd == CMD_PLAY ? " kept" : " dropped"));
            if (cmd == CMD_PLAY) pendingPlay = true;
            // A Pause, Stop or Toggle that follows a remembered Play cancels it (R2-17b): the user changed their mind while the core booted.
            else if (cmd == CMD_PAUSE || cmd == CMD_STOP || cmd == CMD_TOGGLE) pendingPlay = false;
            return;
        }
        OrielLog.i(TAG, "command " + cmd + " arg=" + arg + " -> core (ping " + pingStatus() + ")");
        // The Qt core is the authority for the transport, but a transport that waits for a blocked or frozen Qt thread is
        // worse than one that is applied twice: when the last ping went unanswered for 3 s, pause / play also go straight to
        // ExoPlayer. The core applies its own copy when it wakes (a repeated play or pause changes nothing).
        if (pingSeq > pongSeq && android.os.SystemClock.elapsedRealtime() - pingSentMs > 3000) {
            if (cmd == CMD_PAUSE) { OrielLog.w(TAG, "core not answering: pausing the player directly"); PlayerBridge.pause(); }
            else if (cmd == CMD_PLAY) { OrielLog.w(TAG, "core not answering: playing the player directly"); PlayerBridge.play(); }
        }
        try { nativeCommand(cmd, arg); } catch (UnsatisfiedLinkError e) { lost(e); }
    }

    private static void lost(UnsatisfiedLinkError e) {
        ready = false;
        OrielLog.e(TAG, "natives missing: " + e.getMessage());
    }
}
