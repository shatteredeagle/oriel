// SPDX-License-Identifier: MIT
package org.oriel.auto;

import android.util.Log;
import java.util.ArrayList;
import java.util.List;

/**
 * The two calls the car browse side makes into the C++ core (JNI natives registered by src/app/android/auto_bridge.cpp
 * when the core boots): the ranked catalog search and "load this book (and play)". Both are safe to call from any
 * thread except the Qt one and never throw: when the core is not up they say so (null / false) and the caller falls
 * back to the snapshot or waits for {@code CoreHost}.
 */
public final class CoreBridge {
    private static final String TAG = "OrielAutoBridge";
    private CoreBridge() {}

    /** Ranked hits as flat groups of 5 strings: bookId, title, author, field, score. Null: core or catalog not ready. */
    private static native String[] nativeSearch(String query, int limit);
    /** Loads the book into the player (parked), and plays it once loaded when `play`. False: the core is not running. */
    private static native boolean nativeLoadBook(String bookId, boolean play);

    /** Blocking (waits for the Qt thread, a few ms). Null when the core is not ready or its library is empty. */
    public static List<BrowseLogic.Hit> search(String query, int limit) {
        try {
            String[] r = nativeSearch(query, limit);
            if (r == null) return null;
            List<BrowseLogic.Hit> out = new ArrayList<>();
            for (int i = 0; i + 4 < r.length; i += 5) {
                int score = 0;
                try { score = Integer.parseInt(r[i + 4]); } catch (NumberFormatException ignored) { }
                out.add(new BrowseLogic.Hit(r[i], r[i + 1], r[i + 2], r[i + 3], score));
            }
            return out;
        } catch (UnsatisfiedLinkError e) {
            Log.w(TAG, "natives missing: " + e.getMessage());
            return null;
        }
    }

    /** A car connected: the core pulls the other devices' positions now. Fire and forget; a no-op when the core is not up. */
    private static native void nativeCarConnected();

    public static void carConnected() {
        try { nativeCarConnected(); }
        catch (UnsatisfiedLinkError e) { Log.w(TAG, "natives missing: " + e.getMessage()); }
    }

    public static boolean loadBook(String bookId, boolean play) {
        try { return nativeLoadBook(bookId, play); }
        catch (UnsatisfiedLinkError e) { Log.w(TAG, "natives missing: " + e.getMessage()); return false; }
    }
}
