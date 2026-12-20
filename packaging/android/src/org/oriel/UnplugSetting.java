// SPDX-License-Identifier: MIT
package org.oriel;

/** The "pause on unplug" setting as the Java player sees it: written by the core (any thread) as soon as it knows the value,
 *  read when the ExoPlayer is built. On by default, like the setting. Pure Java so it can be tested on a desktop JDK. */
final class UnplugSetting {
    private static volatile boolean on = true;
    private UnplugSetting() {}
    static boolean get() { return on; }
    /** Returns true when the value changed. */
    static synchronized boolean set(boolean v) { boolean changed = v != on; on = v; return changed; }
    static void resetForTest() { on = true; }
}
