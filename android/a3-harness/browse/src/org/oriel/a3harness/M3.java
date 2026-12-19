// SPDX-License-Identifier: MIT
package org.oriel.a3harness;

import android.content.ComponentName;
import android.content.Context;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import androidx.media3.common.MediaItem;
import androidx.media3.common.Player;
import androidx.media3.session.LibraryResult;
import androidx.media3.session.MediaBrowser;
import androidx.media3.session.SessionToken;
import com.google.common.collect.ImmutableList;
import java.util.concurrent.Callable;
import java.util.concurrent.FutureTask;
import java.util.concurrent.TimeUnit;

/**
 * The Media3 side of the harness: a Media3 MediaBrowser (what newer Android Auto and the Assistant effectively are) used for the
 * parts the framework client cannot do: browse search (onSearch / onGetSearchResult) and play requests that carry a search query
 * as a MediaItem request (onAddMediaItems). Ops: m3search (q), m3playsearch (q or EMPTY), m3playid (id), m3resume.
 */
final class M3 {
    private static final String TAG = Cmd.TAG;
    private final Cmd.Run run;
    private final Handler main = new Handler(Looper.getMainLooper());
    private MediaBrowser b;

    M3(Cmd.Run r) { run = r; }

    private <T> T onMain(final Callable<T> c) throws Exception {
        FutureTask<T> t = new FutureTask<>(c);
        main.post(t);
        return t.get(30, TimeUnit.SECONDS);
    }

    boolean connect(Context ctx) throws Exception {
        final SessionToken token = new SessionToken(ctx, new ComponentName("org.oriel.client", "org.oriel.PlaybackService"));
        long t0 = System.nanoTime();
        try {
            b = onMain(() -> new MediaBrowser.Builder(ctx, token).setApplicationLooper(Looper.getMainLooper()).buildAsync()).get(20, TimeUnit.SECONDS);
        } catch (Exception e) {
            run.fail("m3 connect", String.valueOf(e));
            return false;
        }
        run.info("m3 connect ok in " + (System.nanoTime() - t0) / 1_000_000 + " ms");
        run.ok("m3 connect");
        final String[] cm = new String[1];
        onMain(() -> { Player.Commands c = b.getAvailableCommands(); cm[0] = "playpause=" + c.contains(Player.COMMAND_PLAY_PAUSE) + " setItem=" + c.contains(Player.COMMAND_SET_MEDIA_ITEM)
            + " change=" + c.contains(Player.COMMAND_CHANGE_MEDIA_ITEMS) + " prepare=" + c.contains(Player.COMMAND_PREPARE) + " state=" + b.getPlaybackState(); return null; });
        run.info("m3 commands " + cm[0]);
        return true;
    }

    void release() { try { if (b != null) onMain(() -> { b.release(); return null; }); } catch (Exception ignored) { } }

    void search(final String q) throws Exception {
        LibraryResult<Void> r = onMain(() -> b.search(q, null)).get(15, TimeUnit.SECONDS);
        run.check(r.resultCode == LibraryResult.RESULT_SUCCESS, "m3 search '" + q + "' accepted", "code=" + r.resultCode);
        Thread.sleep(1500);   // the result count arrives through notifySearchResultChanged
        LibraryResult<ImmutableList<MediaItem>> res = onMain(() -> b.getSearchResult(q, 0, 50, null)).get(15, TimeUnit.SECONDS);
        run.check(res.resultCode == LibraryResult.RESULT_SUCCESS, "m3 getSearchResult '" + q + "'", "code=" + res.resultCode);
        if (res.value != null) {
            run.info("m3 search '" + q + "' -> " + res.value.size() + " results");
            for (int i = 0; i < Math.min(5, res.value.size()); i++)
                run.info("  " + res.value.get(i).mediaId + " | " + res.value.get(i).mediaMetadata.title + " | " + res.value.get(i).mediaMetadata.artist);
        }
    }

    void play(final MediaItem item, String name, boolean expectFail) throws Exception {
        onMain(() -> { b.pause(); return null; });
        Thread.sleep(1500);
        onMain(() -> { b.setMediaItem(item); b.prepare(); b.play(); return null; });
        int st = Player.STATE_IDLE;
        boolean playing = false;
        long end = System.currentTimeMillis() + (expectFail ? 6000 : 15000);
        while (System.currentTimeMillis() < end && !playing) {
            final boolean[] pw = new boolean[1];
            onMain(() -> { pw[0] = b.getMediaMetadata().albumTitle != null && (b.isPlaying() || (b.getPlayWhenReady() && b.getPlaybackState() != Player.STATE_IDLE)); return null; });
            playing = pw[0];
            if (!playing) Thread.sleep(250);
        }
        final String[] info = new String[1];
        onMain(() -> { info[0] = "state=" + b.getPlaybackState() + " pwr=" + b.getPlayWhenReady() + " title=" + b.getMediaMetadata().title
            + " album=" + b.getMediaMetadata().albumTitle + " err=" + b.getPlayerError(); return null; });
        run.info(name + " -> " + info[0]);
        if (expectFail) run.check(!playing, name + " is refused (no playback)", info[0]);
        else run.check(playing, name + " starts playing", info[0]);
        onMain(() -> { b.pause(); return null; });
        Thread.sleep(800);
    }

    void playSearch(String q, boolean expectFail) throws Exception {
        String query = q.equals("EMPTY") ? "" : q;
        MediaItem it = new MediaItem.Builder().setRequestMetadata(new MediaItem.RequestMetadata.Builder().setSearchQuery(query).build()).build();
        play(it, "m3 play from search '" + query + "'", expectFail);
    }

    void playId(String id, boolean expectFail) throws Exception {
        play(new MediaItem.Builder().setMediaId(id).build(), "m3 play media id " + id, expectFail);
    }

    /** A bare play() on a session with nothing loaded: Media3 must ask onPlaybackResumption and the last book must start. */
    void resume() throws Exception {
        final String[] before = new String[1];
        onMain(() -> { before[0] = "state=" + b.getPlaybackState() + " items=" + b.getMediaItemCount(); return null; });
        run.info("m3 resume before: " + before[0]);
        onMain(() -> { b.play(); return null; });
        boolean playing = false;
        long end = System.currentTimeMillis() + 15000;
        while (System.currentTimeMillis() < end && !playing) {
            final boolean[] pw = new boolean[1];
            onMain(() -> { pw[0] = b.getMediaMetadata().albumTitle != null && b.getPlayWhenReady(); return null; });
            playing = pw[0];
            if (!playing) Thread.sleep(250);
        }
        final String[] info = new String[1];
        onMain(() -> { info[0] = "state=" + b.getPlaybackState() + " pwr=" + b.getPlayWhenReady() + " album=" + b.getMediaMetadata().albumTitle; return null; });
        run.info("m3 resume after: " + info[0]);
        run.check(playing, "m3 resume: play() restores the last book", info[0]);
        onMain(() -> { b.pause(); return null; });
        Thread.sleep(800);
    }
}
