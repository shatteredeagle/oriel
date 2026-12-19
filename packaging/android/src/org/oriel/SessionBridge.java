// SPDX-License-Identifier: MIT
package org.oriel;

import android.os.Handler;
import android.os.Looper;

/**
 * Static entry points for AndroidMediaSession (C++, any thread). Everything is applied on the main
 * thread to the SessionModel, then the BookPlayer is told to re-read it. The model outlives the
 * service, so state pushed before the service exists is not lost.
 */
public final class SessionBridge {
    private static final Handler MAIN = new Handler(Looper.getMainLooper());
    static final SessionModel model = new SessionModel();
    private static BookPlayer player;                 // main thread only

    private SessionBridge() {}

    static void bind(BookPlayer p) { player = p; }
    static void unbind() { player = null; }

    private static void changed() { if (player != null) player.modelChanged(); }

    public static void setMetadata(final String title, final String artist, final String album, final String chapterTitle,
                                   final double durationSec, final String artPath) {
        MAIN.post(new Runnable() { public void run() {
            model.title = title; model.author = artist; model.album = album; model.chapterTitle = chapterTitle;
            model.durationSec = durationSec; model.artPath = artPath == null ? "" : artPath;
            changed();
        } });
    }

    public static void setChapters(final String[] titles, final double[] starts, final double[] ends) {
        MAIN.post(new Runnable() { public void run() {
            model.timeline = titles.length == 0 ? null : new ChapterTimeline(titles, starts, ends, model.durationSec);
            changed();
        } });
    }

    public static void setPlayback(final int status, final double rate) {
        MAIN.post(new Runnable() { public void run() {
            model.status = status; model.rate = rate > 0 ? rate : 1.0;
            changed();
        } });
    }

    public static void setPosition(final double sec) {
        MAIN.post(new Runnable() { public void run() {
            boolean far = model.drifted(sec, 1.5);
            double prevChapterEnd = model.timeline == null ? Double.MAX_VALUE
                : model.timeline.endSec(Math.max(0, model.timeline.indexAt(model.positionSec())));
            model.setPosition(sec);
            // Crossing into another chapter is announced by a metadata push from the core; a jump or drift
            // needs a state refresh so the notification progress follows.
            if (far || sec >= prevChapterEnd) changed();
        } });
    }

    public static void notifySeeked(final double sec) {
        MAIN.post(new Runnable() { public void run() { model.setPosition(sec); if (player != null) player.modelSeeked(); } });
    }

    public static void setBookId(final String id) {
        MAIN.post(new Runnable() { public void run() { model.bookId = id == null ? "" : id; changed(); } });
    }

    /** mode 0 off, 1 minutes (remainingSec left), 2 end of chapter. */
    public static void setSleep(final int mode, final int remainingSec) {
        MAIN.post(new Runnable() { public void run() {
            model.sleepMode = mode; model.sleepRemainingSec = remainingSec;
            if (mode != 1) model.sleepSelectedMin = 0;
            if (player != null) player.actionsChanged();
        } });
    }

    public static void setError(final String message) {
        MAIN.post(new Runnable() { public void run() { model.error = message == null ? "" : message; changed(); } });
    }

    public static void setEnded(final boolean ended) {
        MAIN.post(new Runnable() { public void run() { if (model.ended != ended) { model.ended = ended; changed(); } } });
    }

    public static void setCapabilities(final boolean next, final boolean previous) {
        MAIN.post(new Runnable() { public void run() { model.canNext = next; model.canPrevious = previous; changed(); } });
    }
}
