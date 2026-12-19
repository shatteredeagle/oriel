// SPDX-License-Identifier: MIT
package org.oriel.a3harness;

import android.content.BroadcastReceiver;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.media.MediaMetadata;
import android.media.browse.MediaBrowser;
import android.media.session.MediaController;
import android.media.session.PlaybackState;
import android.os.Bundle;
import android.os.Handler;
import android.os.HandlerThread;
import android.util.Log;
import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;

/**
 * Throwaway client of org.oriel.client's PlaybackService, the way Android Auto talks to it (platform MediaBrowser and
 * MediaController). Driven by:  am broadcast -n org.oriel.a3harness/.Cmd --es op <op> [--es q <query>] [--es id <id>]
 * ops: browse (walk the whole tree), item (id), playsearch (q; empty q allowed), playid (id), state, pause, hints
 * (root hints as a car sends them: --ei limit N, --ez offline true, --ez recent true).
 * Every result line is logcat tag ORIELA3: "PASS <name>" / "FAIL <name>: <why>" / "INFO ..."; "DONE op pass=N fail=M" last.
 */
public final class Cmd extends BroadcastReceiver {
    static final String TAG = "ORIELA3";
    static final ComponentName SERVICE = new ComponentName("org.oriel.client", "org.oriel.PlaybackService");

    @Override public void onReceive(final Context ctx, final Intent in) {
        final BroadcastReceiver.PendingResult pr = goAsync();
        final Bundle ex = in.getExtras() == null ? new Bundle() : in.getExtras();
        new Thread(new Runnable() { @Override public void run() {
            Run r = new Run(ctx.getApplicationContext(), ex);
            try { r.go(ex.getString("op", "browse")); }
            catch (Throwable t) { r.fail("exception", Log.getStackTraceString(t)); }
            finally { r.done(ex.getString("op", "browse")); pr.finish(); }
        } }, "a3harness").start();
    }

    static final class Run {
        final Context ctx;
        final Bundle ex;
        int pass, fail;
        final HandlerThread ht = new HandlerThread("a3cb");
        Handler h;
        MediaBrowser browser;
        MediaController controller;

        Run(Context c, Bundle e) { ctx = c; ex = e; ht.start(); h = new Handler(ht.getLooper()); }

        void info(String s) { Log.i(TAG, "INFO " + s); }
        void ok(String n) { pass++; Log.i(TAG, "PASS " + n); }
        void fail(String n, String why) { fail++; Log.i(TAG, "FAIL " + n + ": " + why); }
        void check(boolean c, String n, String why) { if (c) ok(n); else fail(n, why); }
        void done(String op) {
            if (browser != null) try { browser.disconnect(); } catch (RuntimeException ignored) { }
            ht.quitSafely();
            Log.i(TAG, "DONE " + op + " pass=" + pass + " fail=" + fail);
        }

        boolean connect() throws Exception {
            final CountDownLatch l = new CountDownLatch(1);
            final boolean[] okc = {false};
            final long t0 = System.nanoTime();
            Bundle hints = new Bundle();
            // What Android Auto sends: a limit of 4 root children, browsable only.
            hints.putInt("androidx.media.MediaBrowserCompat.Extras.KEY_ROOT_CHILDREN_LIMIT", ex.getInt("limit", 4));
            hints.putBoolean("androidx.media.MediaBrowserCompat.Extras.KEY_ROOT_CHILDREN_SUPPORTED_FLAGS", true);
            if (ex.getBoolean("offline")) hints.putBoolean("android.service.media.extra.OFFLINE", true);
            if (ex.getBoolean("recent")) hints.putBoolean("android.service.media.extra.RECENT", true);
            if (ex.getBoolean("suggested")) hints.putBoolean("android.service.media.extra.SUGGESTED", true);
            h.post(new Runnable() { @Override public void run() {
                browser = new MediaBrowser(ctx, SERVICE, new MediaBrowser.ConnectionCallback() {
                    @Override public void onConnected() { okc[0] = true; l.countDown(); }
                    @Override public void onConnectionFailed() { l.countDown(); }
                    @Override public void onConnectionSuspended() { Log.i(TAG, "INFO connection suspended"); }
                }, hints);
                browser.connect();
            } });
            boolean got = l.await(20, TimeUnit.SECONDS);
            info("connect " + (okc[0] ? "ok" : "failed") + " in " + (System.nanoTime() - t0) / 1_000_000 + " ms");
            check(got && okc[0], "connect", got ? "connection failed (package rejected?)" : "timeout");
            if (okc[0]) controller = new MediaController(ctx, browser.getSessionToken());
            return okc[0];
        }

        /** Children of a parent, blocking. Null on error or timeout. */
        List<MediaBrowser.MediaItem> children(final String parent, long timeoutMs, final String[] err) throws Exception {
            final CountDownLatch l = new CountDownLatch(1);
            final List<List<MediaBrowser.MediaItem>> out = new ArrayList<>();
            final long t0 = System.nanoTime();
            h.post(new Runnable() { @Override public void run() {
                browser.subscribe(parent, new MediaBrowser.SubscriptionCallback() {
                    @Override public void onChildrenLoaded(String p, List<MediaBrowser.MediaItem> kids) { out.add(kids); l.countDown(); }
                    @Override public void onError(String p) { err[0] = "error callback"; l.countDown(); }
                });
            } });
            boolean got = l.await(timeoutMs, TimeUnit.MILLISECONDS);
            h.post(new Runnable() { @Override public void run() { browser.unsubscribe(parent); } });
            if (!got) { err[0] = "timeout"; return null; }
            info("children " + parent + " " + (out.isEmpty() ? "-" : out.get(0).size()) + " in " + (System.nanoTime() - t0) / 1_000_000 + " ms");
            return out.isEmpty() ? null : out.get(0);
        }

        String desc(MediaBrowser.MediaItem it) {
            Bundle e = it.getDescription().getExtras();
            return it.getMediaId() + " | " + it.getDescription().getTitle() + " | " + it.getDescription().getSubtitle()
                + (it.isPlayable() ? " [playable" : " [folder") + (e == null ? "" : " completion=" + e.getInt("android.media.extra.PLAYBACK_STATUS", -1)
                + " pct=" + e.getDouble("androidx.media.MediaItem.Extras.COMPLETION_PERCENTAGE", -1) + " dl=" + e.getLong("android.media.extra.DOWNLOAD_STATUS", -1)) + "]"
                + " art=" + it.getDescription().getIconUri();
        }

        void go(String op) throws Exception {
            if (op.startsWith("m3")) {
                M3 m = new M3(this);
                try {
                    if (!m.connect(ctx)) return;
                    boolean ef = ex.getBoolean("expectfail");
                    switch (op) {
                        case "m3search": m.search(ex.getString("q", "")); break;
                        case "m3playsearch": m.playSearch(ex.getString("q", ""), ef); break;
                        case "m3resume": m.resume(); break;
                        case "m3playid": m.playId(ex.getString("id", ""), ef); break;
                        default: fail("op", "unknown " + op);
                    }
                } finally { m.release(); }
                return;
            }
            if (!connect()) return;
            String root = browser.getRoot();
            info("root " + root + " extras=" + browser.getExtras());
            switch (op) {
                case "browse": browse(root); break;
                case "hints": hints(root); break;
                case "item": item(ex.getString("id", "")); break;
                case "playsearch": playSearch(ex.getString("q", "")); break;
                case "playid": playId(ex.getString("id", "")); break;
                case "state": state(); break;
                case "pause": controller.getTransportControls().pause(); Thread.sleep(500); state(); break;
                default: fail("op", "unknown " + op);
            }
        }

        void hints(String root) throws Exception {
            String[] err = new String[1];
            List<MediaBrowser.MediaItem> k = children(root, 15000, err);
            check(k != null, "hints root children", String.valueOf(err[0]));
            if (k == null) return;
            for (MediaBrowser.MediaItem it : k) info("root child " + desc(it));
            info("root=" + root + " count=" + k.size());
        }

        void browse(String root) throws Exception {
            String[] err = new String[1];
            long t0 = System.nanoTime();
            List<MediaBrowser.MediaItem> tabs = children(root, 15000, err);
            check(tabs != null, "root children", String.valueOf(err[0]));
            if (tabs == null) return;
            long ms = (System.nanoTime() - t0) / 1_000_000;
            info("first answer (children of root) " + ms + " ms after connect");
            check(tabs.size() <= 4 && tabs.size() > 0, "at most 4 tabs", "got " + tabs.size());
            for (MediaBrowser.MediaItem t : tabs) {
                info("tab " + desc(t));
                check(t.isBrowsable() && !t.isPlayable(), "tab is a folder " + t.getMediaId(), "flags");
                List<MediaBrowser.MediaItem> k = children(t.getMediaId(), 15000, err);
                check(k != null, "children of " + t.getMediaId(), String.valueOf(err[0]));
                if (k == null) continue;
                for (int i = 0; i < Math.min(3, k.size()); i++) info("  " + desc(k.get(i)));
                if (t.getMediaId().equals("tab:library")) {
                    for (MediaBrowser.MediaItem sub : k) {
                        List<MediaBrowser.MediaItem> kk = children(sub.getMediaId(), 15000, err);
                        check(kk != null, "children of " + sub.getMediaId(), String.valueOf(err[0]));
                        if (kk == null || kk.isEmpty()) continue;
                        info("  " + sub.getMediaId() + " first: " + desc(kk.get(0)));
                        MediaBrowser.MediaItem f = kk.get(0);
                        List<MediaBrowser.MediaItem> k3 = f.isBrowsable() ? children(f.getMediaId(), 15000, err) : kk;
                        check(k3 != null && !k3.isEmpty() && k3.get(0).isPlayable(), "library path reaches a playable book under " + sub.getMediaId(), String.valueOf(err[0]));
                    }
                } else if (!k.isEmpty()) {
                    check(k.get(0).isPlayable() && k.get(0).getMediaId().startsWith("book:"), "tab leaf is a playable book " + t.getMediaId(), "first=" + k.get(0).getMediaId());
                    Bundle e = k.get(0).getDescription().getExtras();
                    check(e != null && e.containsKey("android.media.extra.PLAYBACK_STATUS") && e.containsKey("android.media.extra.DOWNLOAD_STATUS"),
                        "book has completion and download extras " + t.getMediaId(), "extras=" + e);
                    check(k.get(0).getDescription().getIconUri() != null && String.valueOf(k.get(0).getDescription().getIconUri()).startsWith("content://org.oriel.client.covers/"),
                        "book artwork is a covers uri " + t.getMediaId(), String.valueOf(k.get(0).getDescription().getIconUri()));
                }
            }
            List<MediaBrowser.MediaItem> bad = children("nope:nothing", 8000, err);
            check(bad == null, "unknown parent is an error, not an empty list", "got a list");
        }

        void item(final String id) throws Exception {
            final CountDownLatch l = new CountDownLatch(1);
            final MediaBrowser.MediaItem[] r = new MediaBrowser.MediaItem[1];
            h.post(new Runnable() { @Override public void run() {
                browser.getItem(id, new MediaBrowser.ItemCallback() {
                    @Override public void onItemLoaded(MediaBrowser.MediaItem item) { r[0] = item; l.countDown(); }
                    @Override public void onError(String i) { l.countDown(); }
                });
            } });
            l.await(10, TimeUnit.SECONDS);
            if (ex.getBoolean("expectfail")) check(r[0] == null, "getItem " + id + " is an error", "found an item"); else check(r[0] != null, "getItem " + id, "no item");
            if (r[0] != null) info("item " + desc(r[0]));
        }

        void state() {
            PlaybackState s = controller.getPlaybackState();
            MediaMetadata m = controller.getMetadata();
            info("state=" + (s == null ? "null" : s.getState() + " pos=" + s.getPosition() + " speed=" + s.getPlaybackSpeed()
                + " err=" + s.getErrorMessage()) + " title=" + (m == null ? "-" : m.getString(MediaMetadata.METADATA_KEY_TITLE)
                + " album=" + m.getString(MediaMetadata.METADATA_KEY_ALBUM) + " mediaId=" + m.getString(MediaMetadata.METADATA_KEY_MEDIA_ID)));
        }

        /** Waits until the session is playing or buffering, or in error; returns the last state seen (-1 none). */
        int waitPlaying(long ms) throws Exception {
            long end = System.currentTimeMillis() + ms;
            int last = -1;
            while (System.currentTimeMillis() < end) {
                PlaybackState s = controller.getPlaybackState();
                if (s != null) {
                    last = s.getState();
                    if (last == PlaybackState.STATE_PLAYING || last == PlaybackState.STATE_BUFFERING || last == PlaybackState.STATE_ERROR) return last;
                }
                Thread.sleep(200);
            }
            return last;
        }

        void playSearch(String q) throws Exception {
            if (q.equals("EMPTY")) q = "";
            expectPlay("play from search '" + q + "'", () -> controller.getTransportControls().playFromSearch(String.valueOf(ex.getString("q", "")).equals("EMPTY") ? "" : ex.getString("q", ""), new Bundle()));
        }

        void playId(String id) throws Exception {
            expectPlay("play from media id " + id, () -> controller.getTransportControls().playFromMediaId(id, new Bundle()));
        }

        /** Pauses first so a PLAYING seen afterwards is the effect of this request; pauses again at the end (nothing keeps playing). */
        void expectPlay(String name, Runnable request) throws Exception {
            controller.getTransportControls().pause();
            Thread.sleep(1500);
            boolean expectFail = ex.getBoolean("expectfail");
            request.run();
            int st = waitPlaying(expectFail ? 6000 : 15000);
            PlaybackState s = controller.getPlaybackState();
            state();
            if (expectFail) check(st != PlaybackState.STATE_PLAYING && st != PlaybackState.STATE_BUFFERING, name + " is refused (no playback)", "state=" + st);
            else check(st == PlaybackState.STATE_PLAYING || st == PlaybackState.STATE_BUFFERING, name + " starts playing", "state=" + st + (s == null ? "" : " err=" + s.getErrorMessage()));
            controller.getTransportControls().pause();
            Thread.sleep(800);
            state();
        }
    }
}
