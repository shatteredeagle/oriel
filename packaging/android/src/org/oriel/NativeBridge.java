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

    private static native void nativePosition(long ms);
    private static native void nativeFinished();
    private static native void nativeBuffering(boolean buffering);
    private static native void nativeError(String message);
    private static native void nativeSystemPause(int reason);
    private static native void nativeCommand(int cmd, double arg);

    /** Called by C++ once the natives are registered. */
    public static void markReady() {
        ready = true;
        Log.i(TAG, "native side ready");
        if (pendingPlay) {
            pendingPlay = false;
            command(CMD_PLAY, 0);
        }
    }

    /** Called by C++ when the core shuts down. */
    public static void markGone() { ready = false; }

    public static boolean isReady() { return ready; }

    static void position(long ms) { if (ready) try { nativePosition(ms); } catch (UnsatisfiedLinkError e) { lost(e); } }
    static void finished() { if (ready) try { nativeFinished(); } catch (UnsatisfiedLinkError e) { lost(e); } }
    static void buffering(boolean b) { if (ready) try { nativeBuffering(b); } catch (UnsatisfiedLinkError e) { lost(e); } }
    static void error(String m) { if (ready) try { nativeError(m); } catch (UnsatisfiedLinkError e) { lost(e); } }
    static void systemPause(int reason) { if (ready) try { nativeSystemPause(reason); } catch (UnsatisfiedLinkError e) { lost(e); } }

    static void command(int cmd, double arg) {
        if (!ready) {
            Log.i(TAG, "core not ready, command " + cmd + (cmd == CMD_PLAY ? " kept" : " dropped"));
            if (cmd == CMD_PLAY) pendingPlay = true;
            return;
        }
        try { nativeCommand(cmd, arg); } catch (UnsatisfiedLinkError e) { lost(e); }
    }

    private static void lost(UnsatisfiedLinkError e) {
        ready = false;
        Log.w(TAG, "natives missing: " + e.getMessage());
    }
}
