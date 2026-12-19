// SPDX-License-Identifier: MIT
package org.oriel;

/**
 * Maps the whole-book timeline to chapter windows (design 5.2: one window per chapter, the
 * current chapter's duration and position). Pure Java, no Android classes, so it is unit
 * tested on a desktop (packaging/android/test).
 */
public final class ChapterTimeline {
    private final double[] start;
    private final double[] end;
    private final String[] title;

    /** Chapters must be sorted by start; a missing or non-increasing end is taken from the next start. */
    public ChapterTimeline(String[] titles, double[] startsSec, double[] endsSec, double bookDurationSec) {
        int n = Math.min(titles.length, Math.min(startsSec.length, endsSec.length));
        title = new String[n];
        start = new double[n];
        end = new double[n];
        for (int i = 0; i < n; i++) {
            title[i] = titles[i] == null ? "" : titles[i];
            start[i] = Math.max(0, startsSec[i]);
            double limit = i + 1 < n ? startsSec[i + 1] : bookDurationSec;
            double e = endsSec[i];
            if (!(e > start[i])) e = limit;
            if (!(e > start[i])) e = start[i];
            end[i] = e;
        }
    }

    public int size() { return start.length; }
    public String title(int i) { return title[i]; }
    public double startSec(int i) { return start[i]; }
    public double endSec(int i) { return end[i]; }
    public long durationMs(int i) { return Math.round((end[i] - start[i]) * 1000.0); }

    /** Index of the chapter containing absSec, clamped to the first and last. -1 when empty. */
    public int indexAt(double absSec) {
        int idx = start.length == 0 ? -1 : 0;
        for (int i = 0; i < start.length; i++)
            if (start[i] <= absSec + 1e-6) idx = i;
        return idx;
    }

    /** Position inside chapter i for an absolute position, clamped to the chapter. */
    public long positionMs(int i, double absSec) {
        long p = Math.round((absSec - start[i]) * 1000.0);
        return Math.max(0, Math.min(p, durationMs(i)));
    }

    /** Absolute position of posMs inside chapter i. */
    public double absoluteSec(int i, long posMs) {
        return start[i] + Math.max(0, posMs) / 1000.0;
    }

    /** First chapter of the queue window around cur: radius chapters either side. */
    public int windowFrom(int cur, int radius) { return Math.max(0, cur - radius); }

    /** One past the last chapter of the queue window. */
    public int windowTo(int cur, int radius) { return Math.min(start.length, cur + radius + 1); }
}
