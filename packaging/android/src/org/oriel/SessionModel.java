// SPDX-License-Identifier: MIT
package org.oriel;

/**
 * What the C++ core last told us about the book and its playback state (IPlatformMediaSession).
 * Main thread only. BookPlayer renders it; nothing here touches Android classes.
 */
final class SessionModel {
    static final int STOPPED = 0, PAUSED = 1, PLAYING = 2;
    static final int QUEUE_RADIUS = 50;      // chapters either side of the current one (design 16.5)

    String title = "", author = "", album = "", chapterTitle = "", artPath = "";
    double durationSec;
    ChapterTimeline timeline;                // null: the whole book is one window
    int status = STOPPED;
    double rate = 1.0;
    boolean canNext, canPrevious;
    String bookId = "";                      // for the cover uri and the browse item match
    int sleepMode;                           // 0 off, 1 minutes, 2 end of chapter
    int sleepRemainingSec;
    int sleepSelectedMin;                    // the last minutes option chosen from the car (0 unknown)
    String error = "";                       // the core's last playback error, "" when none
    boolean ended;                           // the book was played to its end

    private double posSec;
    private long posStampNs = System.nanoTime();

    boolean hasBook() { return !title.isEmpty() || (timeline != null && timeline.size() > 0); }

    void setPosition(double sec) { posSec = sec; posStampNs = System.nanoTime(); }

    /** The position now, extrapolated from the last report while playing. */
    double positionSec() {
        if (status != PLAYING) return posSec;
        double elapsed = (System.nanoTime() - posStampNs) / 1e9 * rate;
        return posSec + elapsed;
    }

    /** True when sec is more than tolerance away from where the extrapolation says we are. */
    boolean drifted(double sec, double toleranceSec) { return Math.abs(positionSec() - sec) > toleranceSec; }
}
