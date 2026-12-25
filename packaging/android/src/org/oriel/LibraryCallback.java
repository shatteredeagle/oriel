// SPDX-License-Identifier: MIT
package org.oriel;

import android.content.Context;
import android.net.ConnectivityManager;
import android.os.Bundle;
import android.os.FileObserver;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import androidx.annotation.Nullable;
import androidx.media3.common.C;
import androidx.media3.common.MediaItem;
import androidx.media3.common.MediaMetadata;
import androidx.media3.session.LibraryResult;
import androidx.media3.session.MediaConstants;
import androidx.media3.session.MediaLibraryService.LibraryParams;
import androidx.media3.session.MediaLibraryService.MediaLibrarySession;
import androidx.media3.session.MediaSession;
import androidx.media3.session.SessionError;
import com.google.common.collect.ImmutableList;
import com.google.common.util.concurrent.Futures;
import com.google.common.util.concurrent.ListenableFuture;
import com.google.common.util.concurrent.ListeningExecutorService;
import com.google.common.util.concurrent.MoreExecutors;
import java.io.File;
import java.util.ArrayList;
import java.util.Collections;
import java.util.HashSet;
import java.util.List;
import java.util.Set;
import java.util.concurrent.Callable;
import java.util.concurrent.Executors;
import java.util.concurrent.ThreadPoolExecutor;
import java.util.concurrent.TimeUnit;
import org.oriel.auto.BrowseLogic;
import org.oriel.auto.BrowseLogic.Hit;
import org.oriel.auto.BrowseSnapshot;
import org.oriel.auto.BrowseSnapshot.Item;
import org.oriel.auto.CoreBridge;
import org.oriel.auto.SessionProbe;
import org.oriel.auto.SnapshotStore;
import org.oriel.core.CoreHost;

/**
 * The car browse side of the MediaLibraryService (design section 16.3 to 16.7). The tree is served from browse.json
 * (read in Java, no Qt needed, offline); voice search and "play this" use the C++ core once it is ready and fall back
 * to the snapshot titles when it is not; playback resumption works from lastplayed.json before Qt is up. Nothing
 * here starts playback by itself: only an explicit selection, a search, or a media-button / car resume does.
 *
 * Threading: Media3 calls these on the application looper. Everything that can wait (core boot, native calls) runs on
 * a small private pool and answers through a future; the snapshot read is a stat plus, after a change, one parse.
 */
final class LibraryCallback implements MediaLibrarySession.Callback {
    private static final String TAG = "OrielLibrary";
    private static final long CORE_WAIT_MS = 3000;       // search / play: wait for the core this long, then fall back
    private static final long SNAPSHOT_WAIT_MS = 6000;   // children with no snapshot yet while the core boots

    /** Callers whose package name the system verifies and that may browse and start playback (design 16.2 / 16.4). */
    private final Context ctx;
    private final String appId;
    private final boolean debuggable;
    private final SnapshotStore store;
    private final File sessionIni;
    private final Handler main = new Handler(Looper.getMainLooper());
    private final ListeningExecutorService io;
    private final Set<String> subscribed = Collections.synchronizedSet(new HashSet<String>());
    private volatile MediaLibrarySession session;
    private FileObserver observer;

    LibraryCallback(Context context) {
        ctx = context.getApplicationContext();
        appId = ctx.getPackageName();
        debuggable = (ctx.getApplicationInfo().flags & android.content.pm.ApplicationInfo.FLAG_DEBUGGABLE) != 0;
        File dir = CoreHost.dataDir(ctx);
        store = new SnapshotStore(new File(dir, "browse.json"));
        sessionIni = new File(dir, "core-session.ini");
        ThreadPoolExecutor pool = new ThreadPoolExecutor(2, 2, 10, TimeUnit.SECONDS, new java.util.concurrent.LinkedBlockingQueue<Runnable>(),
            r -> { Thread t = new Thread(r, "oriel-browse"); t.setDaemon(true); return t; });
        pool.allowCoreThreadTimeOut(true);
        io = MoreExecutors.listeningDecorator(pool);
    }

    // ---- validation ------------------------------------------------------------------------------------

    /** Library access and custom commands: see AccessPolicy. Also used by AutoSessionCallback for the custom commands. */
    boolean allowed(MediaSession s, MediaSession.ControllerInfo c) {
        boolean companion = (s instanceof MediaLibrarySession) && ((MediaLibrarySession) s).isAutoCompanionController(c);
        boolean ok = AccessPolicy.trusted(c.getPackageName(), appId, c.getUid() == android.os.Process.SYSTEM_UID, companion, c.isTrusted(), debuggable,
            PackageVerifier.isVerifiedAllowed(ctx, c.getPackageName()));
        if (!ok) OrielLog.w(TAG, "untrusted controller " + c.getPackageName() + " uid=" + c.getUid() + " trusted=" + c.isTrusted());
        return ok;
    }

    private static <V> ListenableFuture<LibraryResult<V>> denied() {
        return Futures.immediateFuture(LibraryResult.<V>ofError(new SessionError(SessionError.ERROR_PERMISSION_DENIED, "Not allowed")));
    }

    // ---- state helpers -----------------------------------------------------------------------------------

    private boolean signedIn() { return SessionProbe.isSignedIn(sessionIni); }

    /** No active network: the policy for "offline" in design 16.7 (the root hint EXTRA_OFFLINE is honoured separately). */
    private boolean offline() {
        try {
            ConnectivityManager cm = (ConnectivityManager) ctx.getSystemService(Context.CONNECTIVITY_SERVICE);
            return cm != null && cm.getActiveNetwork() == null;
        } catch (RuntimeException e) {   // no ACCESS_NETWORK_STATE: assume online
            return false;
        }
    }

    /** The snapshot, or null with `why` filled with the result to return (signed out, not loaded, unreadable). */
    private BrowseSnapshot usable(SessionError[] why) {
        if (!signedIn()) {
            why[0] = new SessionError(SessionError.ERROR_SESSION_AUTHENTICATION_EXPIRED, BrowseLogic.MSG_SIGN_IN);
            return null;
        }
        BrowseSnapshot.Loaded l = store.get();
        if (l.status == BrowseSnapshot.Status.OK) return l.snapshot;
        OrielLog.w(TAG, "snapshot not usable: " + l.status + " " + l.detail);
        why[0] = new SessionError(SessionError.ERROR_SESSION_SETUP_REQUIRED, BrowseLogic.MSG_NO_LIBRARY);
        return null;
    }

    /** Polls for the snapshot to appear (the core is booting or loading its first catalog). Runs on the pool. */
    private BrowseSnapshot awaitSnapshot(SessionError[] why) {
        long end = android.os.SystemClock.elapsedRealtime() + SNAPSHOT_WAIT_MS;
        while (true) {
            BrowseSnapshot s = usable(why);
            if (s != null) return s;
            if (why[0].code == SessionError.ERROR_SESSION_AUTHENTICATION_EXPIRED) return null;   // signed out: no point waiting
            if (android.os.SystemClock.elapsedRealtime() >= end) return null;
            try { Thread.sleep(250); } catch (InterruptedException e) { return null; }
        }
    }

    // ---- root ---------------------------------------------------------------------------------------------

    /**
     * Accept every controller (a media button from any app must still work), but only a trusted one (allowed()) gets all
     * player and library commands. Found on the phone (A3a): the default result of Media3 1.11 handed a controller an empty
     * player command set against this BookPlayer, so play from a car or the Assistant was dropped before reaching
     * onAddMediaItems. An untrusted controller gets transport commands only and no library or custom session commands.
     */
    @Override
    public MediaSession.ConnectionResult onConnect(MediaSession s, MediaSession.ControllerInfo c) {
        if (!allowed(s, c)) {
            androidx.media3.common.Player.Commands.Builder t = new androidx.media3.common.Player.Commands.Builder().addAll(TRANSPORT_COMMANDS);
            return new MediaSession.ConnectionResult.AcceptedResultBuilder(s)
                .setAvailableSessionCommands(androidx.media3.session.SessionCommands.EMPTY)
                .setAvailablePlayerCommands(t.build()).build();
        }
        androidx.media3.common.Player.Commands.Builder all = new androidx.media3.common.Player.Commands.Builder().addAllCommands();
        return new MediaSession.ConnectionResult.AcceptedResultBuilder(s)
            .setAvailableSessionCommands(MediaSession.ConnectionResult.DEFAULT_SESSION_AND_LIBRARY_COMMANDS)
            .setAvailablePlayerCommands(all.build()).build();
    }

    /** What an untrusted controller may do: play, pause, stop, skip and seek, and read what is playing. */
    static final int[] TRANSPORT_COMMANDS = {
        androidx.media3.common.Player.COMMAND_PLAY_PAUSE, androidx.media3.common.Player.COMMAND_PREPARE, androidx.media3.common.Player.COMMAND_STOP,
        androidx.media3.common.Player.COMMAND_SEEK_TO_NEXT, androidx.media3.common.Player.COMMAND_SEEK_TO_PREVIOUS,
        androidx.media3.common.Player.COMMAND_SEEK_TO_NEXT_MEDIA_ITEM, androidx.media3.common.Player.COMMAND_SEEK_TO_PREVIOUS_MEDIA_ITEM,
        androidx.media3.common.Player.COMMAND_SEEK_FORWARD, androidx.media3.common.Player.COMMAND_SEEK_BACK,
        androidx.media3.common.Player.COMMAND_GET_CURRENT_MEDIA_ITEM, androidx.media3.common.Player.COMMAND_GET_METADATA,
        androidx.media3.common.Player.COMMAND_GET_TIMELINE,
    };

    @Override
    public ListenableFuture<LibraryResult<MediaItem>> onGetLibraryRoot(
            MediaLibrarySession s, MediaSession.ControllerInfo browser, @Nullable LibraryParams params) {
        session = s;
        final long t0 = android.os.SystemClock.elapsedRealtime();
        if (!allowed(s, browser)) { OrielLog.w(TAG, "getLibraryRoot from " + browser.getPackageName() + " DENIED"); return denied(); }
        // Nothing below waits: the root never depends on the core, the snapshot or the network (an Android Auto tile that
        // gets a slow or failed root shows "opened on the phone" instead of the car media UI).
        CoreHost.ensureStarted(ctx);        // warm-up: the core boots while the car draws its first screen
        startObserver();
        BrowseLogic.RootHints h = hints(params);
        MediaItem root = new MediaItem.Builder().setMediaId(BrowseLogic.rootNodeFor(h))
            .setMediaMetadata(new MediaMetadata.Builder().setTitle("Oriel").setIsBrowsable(true).setIsPlayable(false)
                .setMediaType(MediaMetadata.MEDIA_TYPE_FOLDER_MIXED).build()).build();
        OrielLog.i(TAG, "getLibraryRoot from " + browser.getPackageName() + " uid=" + browser.getUid() + " -> " + root.mediaId + " in "
            + (android.os.SystemClock.elapsedRealtime() - t0) + " ms; hints offline=" + h.offline + " recent=" + h.recent + " suggested=" + h.suggested);
        Bundle ex = new Bundle();
        ex.putInt(MediaConstants.EXTRAS_KEY_CONTENT_STYLE_BROWSABLE, MediaConstants.EXTRAS_VALUE_CONTENT_STYLE_LIST_ITEM);
        ex.putInt(MediaConstants.EXTRAS_KEY_CONTENT_STYLE_PLAYABLE, MediaConstants.EXTRAS_VALUE_CONTENT_STYLE_LIST_ITEM);
        return Futures.immediateFuture(LibraryResult.ofItem(root, new LibraryParams.Builder().setExtras(ex)
            .setOffline(h.offline).setRecent(h.recent).setSuggested(h.suggested).build()));
    }

    static BrowseLogic.RootHints hints(@Nullable LibraryParams p) {
        if (p == null) return BrowseLogic.RootHints.defaults();
        int limit = p.extras != null ? p.extras.getInt(MediaConstants.EXTRAS_KEY_ROOT_CHILDREN_LIMIT, 4) : 4;
        boolean browsable = p.extras == null || p.extras.getBoolean(MediaConstants.EXTRA_KEY_ROOT_CHILDREN_BROWSABLE_ONLY, true);
        return new BrowseLogic.RootHints(limit, browsable, p.isOffline, p.isRecent, p.isSuggested);
    }

    // ---- browsing ------------------------------------------------------------------------------------------

    @Override
    public ListenableFuture<LibraryResult<MediaItem>> onGetItem(MediaLibrarySession s, MediaSession.ControllerInfo browser, String mediaId) {
        if (!allowed(s, browser)) return denied();
        if (BrowseLogic.ROOT_RECENT.equals(mediaId) || BrowseLogic.ROOT_OFFLINE.equals(mediaId) || BrowseSnapshot.ROOT.equals(mediaId))
            return Futures.immediateFuture(LibraryResult.ofItem(new MediaItem.Builder().setMediaId(mediaId)
                .setMediaMetadata(new MediaMetadata.Builder().setTitle("Oriel").setIsBrowsable(true).setIsPlayable(false)
                    .setMediaType(MediaMetadata.MEDIA_TYPE_FOLDER_MIXED).build()).build(), null));
        SessionError[] why = new SessionError[1];
        BrowseSnapshot snap = usable(why);
        Item it = snap == null ? null : snap.find(mediaId);
        if (it == null) {
            // A book the tree does not hold (outside the caps) can still be described from the last played record.
            CoreHost.LastPlayed lp = CoreHost.lastPlayed(ctx);
            String bid = BrowseLogic.bookIdOf(mediaId);
            if (bid != null && lp != null && bid.equals(lp.bookId) && signedIn())
                return Futures.immediateFuture(LibraryResult.ofItem(Items.fromLastPlayed(appId, lp), null));
            return Futures.immediateFuture(LibraryResult.<MediaItem>ofError(snap == null ? why[0]
                : new SessionError(SessionError.ERROR_BAD_VALUE, BrowseLogic.MSG_UNKNOWN_ITEM)));
        }
        return Futures.immediateFuture(LibraryResult.ofItem(Items.toMediaItem(appId, it), null));
    }

    @Override
    public ListenableFuture<LibraryResult<ImmutableList<MediaItem>>> onGetChildren(
            final MediaLibrarySession s, MediaSession.ControllerInfo browser, final String parentId,
            final int page, final int pageSize, @Nullable final LibraryParams params) {
        if (!allowed(s, browser)) return denied();
        final int limit = hints(params).limit;
        final long t0 = android.os.SystemClock.elapsedRealtime();
        SessionError[] why = new SessionError[1];
        BrowseSnapshot snap = usable(why);
        if (snap != null) {
            LibraryResult<ImmutableList<MediaItem>> r = children(snap, parentId, page, pageSize, limit);
            OrielLog.i(TAG, "getChildren " + parentId + " from " + browser.getPackageName() + " -> " + (r.value == null ? "error " + r.resultCode : r.value.size() + " items")
                + " from the snapshot in " + (android.os.SystemClock.elapsedRealtime() - t0) + " ms");
            return Futures.immediateFuture(r);
        }
        OrielLog.w(TAG, "getChildren " + parentId + " from " + browser.getPackageName() + ": snapshot unusable (" + why[0].message + "), waiting up to " + SNAPSHOT_WAIT_MS + " ms");
        if (why[0].code == SessionError.ERROR_SESSION_AUTHENTICATION_EXPIRED)
            return Futures.immediateFuture(LibraryResult.<ImmutableList<MediaItem>>ofError(why[0]));
        // No snapshot yet and the user is signed in: the core is probably still loading the first catalog. Wait a bit
        // (no spinner is possible in the car, but an error right away would be wrong), then give the documented message.
        CoreHost.ensureStarted(ctx);
        return io.submit(new Callable<LibraryResult<ImmutableList<MediaItem>>>() {
            @Override public LibraryResult<ImmutableList<MediaItem>> call() {
                SessionError[] w = new SessionError[1];
                BrowseSnapshot sn = awaitSnapshot(w);
                return sn != null ? children(sn, parentId, page, pageSize, limit) : LibraryResult.<ImmutableList<MediaItem>>ofError(w[0]);
            }
        });
    }

    private LibraryResult<ImmutableList<MediaItem>> children(BrowseSnapshot snap, String parentId, int page, int pageSize, int rootLimit) {
        List<Item> all = BrowseLogic.children(snap, parentId, rootLimit);
        if (all == null) return LibraryResult.ofError(new SessionError(SessionError.ERROR_BAD_VALUE, BrowseLogic.MSG_UNKNOWN_ITEM));
        ImmutableList.Builder<MediaItem> b = ImmutableList.builder();
        for (Item it : BrowseLogic.page(all, page, pageSize)) b.add(Items.toMediaItem(appId, it));
        return LibraryResult.ofItemList(b.build(), null);
    }

    @Override
    public ListenableFuture<LibraryResult<Void>> onSubscribe(MediaLibrarySession s, MediaSession.ControllerInfo browser, String parentId, @Nullable LibraryParams params) {
        if (!allowed(s, browser)) return denied();
        subscribed.add(parentId);
        return Futures.immediateFuture(LibraryResult.ofVoid());
    }

    @Override
    public ListenableFuture<LibraryResult<Void>> onUnsubscribe(MediaLibrarySession s, MediaSession.ControllerInfo browser, String parentId) {
        subscribed.remove(parentId);
        return Futures.immediateFuture(LibraryResult.ofVoid());
    }

    /** Re-publish the lists a car has open when the core rewrites the snapshot (a catalog load, a download, progress). */
    private synchronized void startObserver() {
        if (observer != null) return;
        File dir = store.file().getParentFile();
        observer = new FileObserver(dir.getPath(), FileObserver.MOVED_TO | FileObserver.CLOSE_WRITE) {
            @Override public void onEvent(int event, @Nullable String path) {
                if ("browse.json".equals(path)) main.removeCallbacks(notifyChanged);
                if ("browse.json".equals(path)) main.postDelayed(notifyChanged, 500);
            }
        };
        observer.startWatching();
    }

    private final Runnable notifyChanged = new Runnable() {
        @Override public void run() {
            MediaLibrarySession s = session;
            BrowseSnapshot snap = store.snapshot();
            if (s == null) return;
            List<String> ids;
            synchronized (subscribed) { ids = new ArrayList<>(subscribed); }
            for (String id : ids) {
                List<Item> c = snap == null ? null : BrowseLogic.children(snap, id, 4);
                try { s.notifyChildrenChanged(id, c == null ? 0 : c.size(), null); } catch (RuntimeException e) { OrielLog.w(TAG, "notify failed: " + e); }
            }
        }
    };

    // ---- search ---------------------------------------------------------------------------------------------

    /**
     * Ranked hits for a query: the core's search when it is (or soon is) ready, else the snapshot titles. Runs on the
     * pool. Empty query: no hits. Never null.
     */
    private List<Hit> rank(String query, int limit) {
        if (query == null || query.trim().isEmpty()) return new ArrayList<>();
        CoreHost.ensureStarted(ctx);
        if (CoreHost.awaitReady(CORE_WAIT_MS)) {
            List<Hit> r = CoreBridge.search(query, limit);
            if (r != null) return r;
        }
        OrielLog.i(TAG, "core not ready for search, using snapshot titles");
        BrowseSnapshot snap = store.snapshot();
        return snap == null ? new ArrayList<Hit>() : BrowseLogic.searchSnapshot(snap, query, limit);
    }

    @Override
    public ListenableFuture<LibraryResult<Void>> onSearch(final MediaLibrarySession s, final MediaSession.ControllerInfo browser, final String query, @Nullable final LibraryParams params) {
        if (!allowed(s, browser)) return denied();
        io.execute(new Runnable() { @Override public void run() {
            int n = rank(query, 50).size();
            try { s.notifySearchResultChanged(browser, query, n, params); } catch (RuntimeException e) { OrielLog.w(TAG, "notifySearch failed: " + e); }
        } });
        return Futures.immediateFuture(LibraryResult.ofVoid());
    }

    @Override
    public ListenableFuture<LibraryResult<ImmutableList<MediaItem>>> onGetSearchResult(
            MediaLibrarySession s, MediaSession.ControllerInfo browser, final String query, final int page, final int pageSize, @Nullable LibraryParams params) {
        if (!allowed(s, browser)) return denied();
        return io.submit(new Callable<LibraryResult<ImmutableList<MediaItem>>>() {
            @Override public LibraryResult<ImmutableList<MediaItem>> call() {
                List<Hit> hits = BrowseLogic.page(rank(query, 50), page, pageSize);
                BrowseSnapshot snap = store.snapshot();
                ImmutableList.Builder<MediaItem> b = ImmutableList.builder();
                for (Hit h : hits) b.add(Items.fromHit(appId, snap, h));
                return LibraryResult.ofItemList(b.build(), null);
            }
        });
    }

    // ---- playing: media id, voice search, resumption -------------------------------------------------------

    @Override
    public ListenableFuture<List<MediaItem>> onAddMediaItems(final MediaSession s, final MediaSession.ControllerInfo controller, final List<MediaItem> items) {
        OrielLog.i(TAG, "onAddMediaItems from " + controller.getPackageName() + " items=" + items.size()
            + (items.isEmpty() ? "" : " first=" + items.get(0).mediaId + " q=" + items.get(0).requestMetadata.searchQuery));
        if (!(s instanceof MediaLibrarySession) || !allowed((MediaLibrarySession) s, controller))
            return Futures.immediateFailedFuture(new SecurityException("controller not allowed"));
        return io.submit(new Callable<List<MediaItem>>() {
            @Override public List<MediaItem> call() throws Exception {
                for (MediaItem req : items) {
                    String mid = req.mediaId;
                    // Our own chapter queue items (and anything we did not hand out) are not library requests.
                    if (mid != null && mid.startsWith("chapter:")) return items;
                    String query = req.requestMetadata.searchQuery;
                    final MediaItem resolved;
                    String failure = null;
                    String bookId = null;
                    if (mid != null && !mid.isEmpty()) {
                        bookId = resolveMediaId(mid);
                        if (bookId == null) failure = BrowseLogic.MSG_UNKNOWN_ITEM;
                    } else if (query != null) {
                        bookId = resolveQuery(query);
                        if (bookId == null) failure = query.trim().isEmpty() ? BrowseLogic.MSG_NOTHING_TO_PLAY : BrowseLogic.msgNoMatch(query.trim());
                    } else {
                        failure = BrowseLogic.MSG_UNKNOWN_ITEM;
                    }
                    if (bookId != null && offline() && !isDownloaded(bookId)) { failure = BrowseLogic.MSG_OFFLINE_NOT_DOWNLOADED; bookId = null; }
                    if (bookId == null) {
                        OrielLog.i(TAG, "play request mediaId=" + mid + " query=" + (query == null ? "-" : "'" + query + "'") + " refused: " + failure);
                        sendNonFatal(s, controller, failure);
                        throw new IllegalArgumentException(failure);
                    }
                    resolved = describe(bookId);
                    OrielLog.i(TAG, "play request mediaId=" + mid + " query=" + (query == null ? "-" : "'" + query + "'") + " -> book " + bookId);
                    // An explicit selection plays: the core loads the book and starts it at the saved position.
                    if (!ensureCoreAndLoad(bookId, true)) OrielLog.w(TAG, "core not ready: play will start when it is (media button / parked book)");
                    return Collections.singletonList(resolved);
                }
                return items;
            }
        });
    }

    @Override
    public ListenableFuture<MediaSession.MediaItemsWithStartPosition> onPlaybackResumption(MediaSession s, MediaSession.ControllerInfo controller, final boolean isForPlayback) {
        return io.submit(new Callable<MediaSession.MediaItemsWithStartPosition>() {
            @Override public MediaSession.MediaItemsWithStartPosition call() throws Exception {
                if (!signedIn()) throw new IllegalStateException(BrowseLogic.MSG_SIGN_IN);
                BrowseSnapshot snap = store.snapshot();
                CoreHost.LastPlayed lp = CoreHost.lastPlayed(ctx);
                String bookId = BrowseLogic.emptyQueryTarget(snap, lp == null ? null : lp.bookId, offline());
                if (bookId == null) throw new IllegalStateException(BrowseLogic.MSG_NOTHING_TO_PLAY);
                MediaItem item = describe(bookId);
                OrielLog.i(TAG, "resumption forPlayback=" + isForPlayback + " -> book " + bookId);
                // Restoring for display (a notification, the car's now-playing) never starts audio; an explicit play does.
                if (isForPlayback) ensureCoreAndLoad(bookId, true);
                return new MediaSession.MediaItemsWithStartPosition(Collections.singletonList(item), 0, C.TIME_UNSET);
            }
        });
    }

    @Override
    public ListenableFuture<MediaSession.MediaItemsWithStartPosition> onPlaybackResumption(MediaSession s, MediaSession.ControllerInfo controller) {
        return onPlaybackResumption(s, controller, true);
    }

    private boolean ensureCoreAndLoad(String bookId, boolean play) {
        CoreHost.ensureStarted(ctx);
        if (!CoreHost.awaitReady(CORE_WAIT_MS)) {
            // A slow cold start (R3P-9): do not give up after the wait. The request is made when the core reports ready; the
            // core itself waits for the session to be restored before it asks the server. The remembered Play of NativeBridge
            // is the fallback for a request that no longer has a listener (the process died).
            final String id = bookId;
            final boolean p = play;
            CoreHost.addListener(new CoreHost.Listener() {
                @Override public void onCoreReady() {
                    CoreHost.removeListener(this);
                    OrielLog.i(TAG, "core ready late: loading the requested book");
                    CoreBridge.loadBook(id, p);
                }
                @Override public void onCoreFailed(String reason) { CoreHost.removeListener(this); }
            });
            return false;
        }
        return CoreBridge.loadBook(bookId, play);
    }

    private boolean isDownloaded(String bookId) {
        BrowseSnapshot snap = store.snapshot();
        Item it = snap == null ? null : snap.find(BrowseLogic.bookMediaId(bookId));
        return it != null && it.downloaded;
    }

    /** A book media id gives the book; a folder (tab, series, author) gives its first unfinished book, else its first. */
    private String resolveMediaId(String mediaId) {
        String bid = BrowseLogic.bookIdOf(mediaId);
        if (bid != null) return bid;
        BrowseSnapshot snap = store.snapshot();
        return snap == null ? null : BrowseLogic.firstBookUnder(snap, mediaId);
    }

    private String resolveQuery(String query) {
        if (query.trim().isEmpty()) {
            CoreHost.LastPlayed lp = CoreHost.lastPlayed(ctx);
            return BrowseLogic.emptyQueryTarget(store.snapshot(), lp == null ? null : lp.bookId, offline());
        }
        return BrowseLogic.pickForVoice(rank(query, 10));
    }

    private MediaItem describe(String bookId) {
        BrowseSnapshot snap = store.snapshot();
        Item it = snap == null ? null : snap.find(BrowseLogic.bookMediaId(bookId));
        if (it != null) return Items.toMediaItem(appId, it);
        CoreHost.LastPlayed lp = CoreHost.lastPlayed(ctx);
        if (lp != null && bookId.equals(lp.bookId)) return Items.fromLastPlayed(appId, lp);
        return Items.bare(appId, bookId);
    }

    private void sendNonFatal(MediaSession s, MediaSession.ControllerInfo c, String message) {
        try { s.sendError(c, new SessionError(SessionError.ERROR_UNKNOWN, message)); }
        catch (RuntimeException e) { OrielLog.w(TAG, "sendError failed: " + e); }
    }
}
