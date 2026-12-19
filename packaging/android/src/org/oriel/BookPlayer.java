// SPDX-License-Identifier: MIT
package org.oriel;

import android.content.Context;
import android.net.Uri;
import android.os.Bundle;
import android.os.Looper;
import androidx.media3.common.C;
import androidx.media3.common.MediaItem;
import androidx.media3.common.MediaMetadata;
import androidx.media3.common.PlaybackException;
import androidx.media3.common.PlaybackParameters;
import androidx.media3.common.Player;
import androidx.media3.common.SimpleBasePlayer;
import com.google.common.collect.ImmutableList;
import com.google.common.util.concurrent.Futures;
import com.google.common.util.concurrent.ListenableFuture;
import androidx.media3.session.MediaConstants;
import androidx.media3.session.SessionError;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import java.util.function.Consumer;

/**
 * The Player the MediaSession wraps (design 5.2). It is not ExoPlayer: it shows the book's chapters as
 * the queue, the current chapter as the timeline, and forwards every command to the C++ core, which
 * acts through IAudioOutput. State comes from SessionBridge (the core's IPlatformMediaSession calls).
 */
final class BookPlayer extends SimpleBasePlayer {
    private static final long SKIP_MS = 30_000;
    private final SessionModel m = SessionBridge.model;
    private int windowFrom;        // chapter index of playlist item 0, as last rendered

    private final Context ctx;
    private Consumer<SessionError> errorSink = e -> { };   // PlaybackService: session.sendError (non-fatal errors)
    private Runnable buttonsRefresh = () -> { };           // PlaybackService: SessionActions.refresh
    private String lastAuthError = "";

    BookPlayer(Context ctx, Looper looper) {
        super(looper);
        this.ctx = ctx.getApplicationContext();
        SessionBridge.bind(this);
    }

    void setErrorSink(Consumer<SessionError> sink) { errorSink = sink; }
    void setButtonsRefresh(Runnable r) { buttonsRefresh = r; }

    void modelChanged() {
        invalidateState();
        buttonsRefresh.run();
        // A sign-in problem is not a playback failure: tell controllers once, keep the player state (design 16.5).
        String e = m.error;
        if (isAuthError(e) && !e.equals(lastAuthError)) errorSink.accept(new SessionError(SessionError.ERROR_SESSION_AUTHENTICATION_EXPIRED, str("oriel_err_signin")));
        lastAuthError = isAuthError(e) ? e : "";
    }

    void actionsChanged() { buttonsRefresh.run(); }

    private String str(String name, Object... args) {
        int id = ctx.getResources().getIdentifier(name, "string", ctx.getPackageName());
        return args.length == 0 ? ctx.getString(id) : ctx.getString(id, args);
    }

    static boolean isAuthError(String e) {
        if (e == null || e.isEmpty()) return false;
        String s = e.toLowerCase(Locale.ROOT);
        return s.contains("401") || s.contains("403") || s.contains("unauthor") || s.contains("forbidden") || s.contains("sign in")
            || s.contains("log in") || s.contains("token") || s.contains("session expired");
    }

    static boolean isNetworkError(String e) {
        String s = e.toLowerCase(Locale.ROOT);
        return s.contains("network") || s.contains("connect") || s.contains("host") || s.contains("timed out") || s.contains("timeout")
            || s.contains("offline") || s.contains("internet") || s.contains("unreachable");
    }

    void modelSeeked() { invalidateState(); }

    void release2() { SessionBridge.unbind(); }

    boolean hasBookLoaded() { return m.hasBook() && m.status != SessionModel.STOPPED; }

    boolean isPlayingNow() { return m.status == SessionModel.PLAYING; }

    @Override protected State getState() {
        Player.Commands.Builder cmds = new Player.Commands.Builder().addAll(
            Player.COMMAND_PLAY_PAUSE, Player.COMMAND_STOP, Player.COMMAND_GET_CURRENT_MEDIA_ITEM,
            Player.COMMAND_GET_TIMELINE, Player.COMMAND_GET_METADATA, Player.COMMAND_SEEK_IN_CURRENT_MEDIA_ITEM,
            Player.COMMAND_SEEK_BACK, Player.COMMAND_SEEK_FORWARD, Player.COMMAND_SEEK_TO_MEDIA_ITEM,
            // A3a: a car selecting a book (play from media id / search) arrives as setMediaItems; LibraryCallback has already
            // resolved it and told the core to load it, so the player itself has nothing to do (see handleSetMediaItems).
            Player.COMMAND_SET_MEDIA_ITEM, Player.COMMAND_CHANGE_MEDIA_ITEMS, Player.COMMAND_PREPARE);
        if (m.canNext) cmds.addAll(Player.COMMAND_SEEK_TO_NEXT, Player.COMMAND_SEEK_TO_NEXT_MEDIA_ITEM);
        if (m.canPrevious) cmds.addAll(Player.COMMAND_SEEK_TO_PREVIOUS, Player.COMMAND_SEEK_TO_PREVIOUS_MEDIA_ITEM);

        State.Builder b = new State.Builder()
            .setAvailableCommands(cmds.build())
            .setSeekBackIncrementMs(SKIP_MS)
            .setSeekForwardIncrementMs(SKIP_MS);
        if (!m.hasBook() || m.status == SessionModel.STOPPED) {
            // Nothing to play. Keep the last metadata out of the notification. The playlist stays empty on purpose: Media3 asks
            // LibraryCallback.onPlaybackResumption only for a play request on an empty playlist (media button, car resume).
            return b.setPlaybackState(Player.STATE_IDLE).build();
        }
        double abs = m.positionSec();
        List<MediaItemData> items = new ArrayList<>();
        int cur = 0;
        long posMs;
        ChapterTimeline tl = m.timeline;
        if (tl != null && tl.size() > 0) {
            int ci = tl.indexAt(abs);
            windowFrom = tl.windowFrom(ci, SessionModel.QUEUE_RADIUS);
            int to = tl.windowTo(ci, SessionModel.QUEUE_RADIUS);
            for (int i = windowFrom; i < to; i++) items.add(chapterItem(i, tl.title(i), tl.durationMs(i)));
            cur = ci - windowFrom;
            posMs = tl.positionMs(ci, abs);
        } else {
            windowFrom = 0;
            items.add(chapterItem(0, m.chapterTitle.isEmpty() ? m.title : m.chapterTitle, Math.round(m.durationSec * 1000)));
            posMs = Math.round(abs * 1000);
        }
        // Non-auth failures are playback errors with a message the car shows; the user presses play to retry (the core clears it).
        if (!m.error.isEmpty() && !isAuthError(m.error)) {
            boolean net = isNetworkError(m.error);
            String msg = net ? str("oriel_err_network") : str("oriel_err_generic", m.error.length() > 140 ? m.error.substring(0, 140) : m.error);
            b.setPlayerError(new PlaybackException(msg, null,
                net ? PlaybackException.ERROR_CODE_IO_NETWORK_CONNECTION_FAILED : PlaybackException.ERROR_CODE_UNSPECIFIED));
            return b.setPlaylist(items).setCurrentMediaItemIndex(cur).setPlaybackState(Player.STATE_IDLE)
                .setPlaybackParameters(new PlaybackParameters((float) m.rate)).setContentPositionMs(posMs).build();
        }
        // A finished book stays ready and paused at its end (the core restarts it from the top on play); the completion
        // status in the metadata is how the car marks it as played.
        return b.setPlaylist(items)
            .setCurrentMediaItemIndex(cur)
            .setPlaybackState(Player.STATE_READY)
            .setPlayWhenReady(m.status == SessionModel.PLAYING, Player.PLAY_WHEN_READY_CHANGE_REASON_USER_REQUEST)
            .setPlaybackParameters(new PlaybackParameters((float) m.rate))
            .setContentPositionMs(m.status == SessionModel.PLAYING
                ? PositionSupplier.getExtrapolating(posMs, (float) m.rate)
                : PositionSupplier.getConstant(posMs))
            .build();
    }

    private MediaItemData chapterItem(int index, String chapterTitle, long durationMs) {
        MediaMetadata.Builder md = new MediaMetadata.Builder()
            .setTitle(chapterTitle).setArtist(m.author).setAlbumTitle(m.album.isEmpty() ? m.title : m.album)
            .setIsPlayable(true).setIsBrowsable(false)
            .setMediaType(MediaMetadata.MEDIA_TYPE_AUDIO_BOOK_CHAPTER);
        // Art through CoverProvider by book id: a content uri, never a file path or a token url. A book whose id the
        // core has not told us yet (first frames after start) has no art rather than a wrong one.
        Uri art = CoverProvider.uriFor(ctx, m.bookId);
        if (art != null) md.setArtworkUri(art);
        Bundle extras = new Bundle();
        if (m.ended) extras.putInt(MediaConstants.EXTRAS_KEY_COMPLETION_STATUS, MediaConstants.EXTRAS_VALUE_COMPLETION_STATUS_FULLY_PLAYED);
        md.setExtras(extras);
        MediaMetadata meta = md.build();
        // The media id is the book's browse id ("book:<id>"), the same on every chapter: Android Auto matches the playing
        // item to the browse list (now playing mark, live progress bar) by it. The uid stays unique per chapter.
        String mediaId = m.bookId.isEmpty() ? "chapter:" + index : "book:" + m.bookId;
        return new MediaItemData.Builder("chapter:" + index)
            .setMediaItem(new MediaItem.Builder().setMediaId(mediaId).setMediaMetadata(meta).build())
            .setMediaMetadata(meta)
            .setDurationUs(durationMs <= 0 ? C.TIME_UNSET : durationMs * 1000)
            .setIsSeekable(true)
            .build();
    }

    // ---- commands: forwarded to the core, never applied here -----------------------------------

    @Override protected ListenableFuture<?> handleSetPlayWhenReady(boolean playWhenReady) {
        OrielLog.i("OrielSession", "handleSetPlayWhenReady(" + playWhenReady + ") modelStatus=" + m.status + " core ready=" + NativeBridge.isReady());
        NativeBridge.command(playWhenReady ? NativeBridge.CMD_PLAY : NativeBridge.CMD_PAUSE, 0);
        return Futures.immediateVoidFuture();
    }

    // A3a: the queue is the book's chapters, owned by the core. A library selection is applied by LibraryCallback
    // (CoreBridge.loadBook); the items it returns only exist so the session accepts the request.
    @Override protected ListenableFuture<?> handleSetMediaItems(List<MediaItem> mediaItems, int startIndex, long startPositionMs) {
        return Futures.immediateVoidFuture();
    }

    @Override protected ListenableFuture<?> handlePrepare() { return Futures.immediateVoidFuture(); }

    @Override protected ListenableFuture<?> handleStop() {
        NativeBridge.command(NativeBridge.CMD_STOP, 0);
        return Futures.immediateVoidFuture();
    }

    @Override protected ListenableFuture<?> handleSeek(int mediaItemIndex, long positionMs, int seekCommand) {
        switch (seekCommand) {
            case Player.COMMAND_SEEK_TO_NEXT:
            case Player.COMMAND_SEEK_TO_NEXT_MEDIA_ITEM:
                NativeBridge.command(NativeBridge.CMD_NEXT, 0);
                break;
            case Player.COMMAND_SEEK_TO_PREVIOUS:
            case Player.COMMAND_SEEK_TO_PREVIOUS_MEDIA_ITEM:
                NativeBridge.command(NativeBridge.CMD_PREVIOUS, 0);
                break;
            case Player.COMMAND_SEEK_BACK:
                NativeBridge.command(NativeBridge.CMD_SEEK_BY, -SKIP_MS / 1000.0);
                break;
            case Player.COMMAND_SEEK_FORWARD:
                NativeBridge.command(NativeBridge.CMD_SEEK_BY, SKIP_MS / 1000.0);
                break;
            default: {   // seek in the current chapter, or skip to a queue item
                ChapterTimeline tl = m.timeline;
                long pos = positionMs == C.TIME_UNSET ? 0 : positionMs;
                double abs;
                if (tl != null && tl.size() > 0) {
                    int chapter = Math.max(0, Math.min(tl.size() - 1, windowFrom + mediaItemIndex));
                    abs = tl.absoluteSec(chapter, pos);
                } else {
                    abs = pos / 1000.0;
                }
                NativeBridge.command(NativeBridge.CMD_SEEK_TO, abs);
            }
        }
        return Futures.immediateVoidFuture();
    }
}
