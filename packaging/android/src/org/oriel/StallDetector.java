// SPDX-License-Identifier: MIT
package org.oriel;

/**
 * The heartbeat's stall rule: the player claims to be playing but the position has not moved for N beats in a row.
 * Pure Java so packaging/android/test covers it.
 */
final class StallDetector {
    private final int limit;
    private long lastPos = -1;
    private int still;

    StallDetector(int beatsToStall) { limit = beatsToStall; }

    /** One heartbeat. Returns true while the player is stalled (limit or more beats with an unchanged position while playing). */
    boolean beat(boolean playWhenReady, boolean isPlaying, long positionMs) {
        if (!playWhenReady) { reset(); return false; }
        if (isPlaying && positionMs == lastPos) still++; else still = 0;
        lastPos = positionMs;
        return still >= limit;
    }

    int stillBeats() { return still; }

    void reset() { lastPos = -1; still = 0; }
}
