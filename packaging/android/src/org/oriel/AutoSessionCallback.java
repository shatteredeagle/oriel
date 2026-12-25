// SPDX-License-Identifier: MIT
package org.oriel;

import android.os.Bundle;
import androidx.annotation.Nullable;
import androidx.media3.common.MediaItem;
import androidx.media3.session.LibraryResult;
import androidx.media3.session.MediaLibraryService.LibraryParams;
import androidx.media3.session.MediaLibraryService.MediaLibrarySession;
import androidx.media3.session.MediaSession;
import androidx.media3.session.SessionCommand;
import androidx.media3.session.SessionResult;
import com.google.common.collect.ImmutableList;
import com.google.common.util.concurrent.Futures;
import com.google.common.util.concurrent.ListenableFuture;
import java.util.List;

/**
 * The session callback PlaybackService installs: the browse, search and resumption behaviour lives in the delegate
 * (LibraryCallback), this layer adds the car buttons to every accepted connection and runs their commands. Everything
 * else is forwarded unchanged, so the delegate can override any callback method without touching this class.
 */
final class AutoSessionCallback implements MediaLibrarySession.Callback {
    private final MediaLibrarySession.Callback d;
    private final SessionActions actions;

    AutoSessionCallback(MediaLibrarySession.Callback delegate, SessionActions actions) { d = delegate; this.actions = actions; }

    private boolean allowed(MediaSession s, MediaSession.ControllerInfo c) {
        return !(d instanceof LibraryCallback) || ((LibraryCallback) d).allowed(s, c);
    }

    @Override public ListenableFuture<MediaSession.ConnectionResult> onConnectAsync(MediaSession session, MediaSession.ControllerInfo controller) {
        final long t0 = android.os.SystemClock.elapsedRealtime();
        OrielLog.i("OrielLibrary", "connect from " + controller.getPackageName() + " uid=" + controller.getUid() + " trusted=" + controller.isTrusted()
            + " autoCompanion=" + ((session instanceof MediaLibrarySession) && ((MediaLibrarySession) session).isAutoCompanionController(controller)));
        return Futures.transform(d.onConnectAsync(session, controller), r -> {
            OrielLog.i("OrielLibrary", "connect from " + controller.getPackageName() + (r.isAccepted ? " accepted" : " REFUSED") + " in "
                + (android.os.SystemClock.elapsedRealtime() - t0) + " ms");
            if (!r.isAccepted) return r;
            if (!allowed(session, controller)) return r;   // untrusted: transport commands only, no car buttons or custom commands
            return new MediaSession.ConnectionResult.AcceptedResultBuilder(session, controller)
                .setAvailableSessionCommands(SessionActions.withCommands(r.availableSessionCommands))
                .setAvailablePlayerCommands(r.availablePlayerCommands)
                .setMediaButtonPreferences(actions.buttons())
                .setSessionExtras(SessionActions.sessionExtras(r.sessionExtras))
                .setSessionActivity(r.sessionActivity)
                .build();
        }, Runnable::run);
    }

    @Override public ListenableFuture<SessionResult> onCustomCommand(MediaSession session, MediaSession.ControllerInfo controller,
                                                                     SessionCommand command, Bundle args) {
        OrielLog.i("OrielSession", "custom command '" + command.customAction + "' from " + controller.getPackageName());
        if (SessionActions.handles(command)) {
            if (!allowed(session, controller)) {
                OrielLog.w("OrielSession", "custom command '" + command.customAction + "' refused for untrusted " + controller.getPackageName());
                return Futures.immediateFuture(new SessionResult(SessionResult.RESULT_ERROR_PERMISSION_DENIED));
            }
            actions.run(command.customAction);
            return Futures.immediateFuture(new SessionResult(SessionResult.RESULT_SUCCESS));
        }
        return d.onCustomCommand(session, controller, command, args);
    }

    // ---- unchanged forwards ----

    @Override public void onPostConnect(MediaSession s, MediaSession.ControllerInfo c) { d.onPostConnect(s, c); }
    @Override public void onDisconnected(MediaSession s, MediaSession.ControllerInfo c) { OrielLog.i("OrielLibrary", "disconnected " + c.getPackageName()); d.onDisconnected(s, c); }
    @Override public int onPlayerCommandRequest(MediaSession s, MediaSession.ControllerInfo c, int cmd) {
        if (cmd == androidx.media3.common.Player.COMMAND_PLAY_PAUSE || cmd == androidx.media3.common.Player.COMMAND_STOP || cmd == androidx.media3.common.Player.COMMAND_PREPARE)
            OrielLog.i("OrielSession", "player command " + cmd + " (1 play/pause, 3 prepare, 13 stop) from " + c.getPackageName() + " playWhenReady=" + s.getPlayer().getPlayWhenReady());
        return d.onPlayerCommandRequest(s, c, cmd);
    }
    @Override public ListenableFuture<List<MediaItem>> onAddMediaItems(MediaSession s, MediaSession.ControllerInfo c, List<MediaItem> items) { return d.onAddMediaItems(s, c, items); }
    @Override public ListenableFuture<MediaSession.MediaItemsWithStartPosition> onSetMediaItems(MediaSession s, MediaSession.ControllerInfo c, List<MediaItem> items, int i, long p) { return d.onSetMediaItems(s, c, items, i, p); }
    @Override public ListenableFuture<MediaSession.MediaItemsWithStartPosition> onPlaybackResumption(MediaSession s, MediaSession.ControllerInfo c) { return d.onPlaybackResumption(s, c); }
    @Override public ListenableFuture<MediaSession.MediaItemsWithStartPosition> onPlaybackResumption(MediaSession s, MediaSession.ControllerInfo c, boolean isForPlayback) { return d.onPlaybackResumption(s, c, isForPlayback); }
    @Override public boolean onMediaButtonEvent(MediaSession s, MediaSession.ControllerInfo c, android.content.Intent i) {
        OrielLog.i("OrielSession", "media button event from " + c.getPackageName() + " key=" + keyEventOf(i));
        return d.onMediaButtonEvent(s, c, i);
    }
    /** API 33 added the typed getParcelableExtra; minSdk is 28, so older releases use the deprecated form. Never throws. */
    @SuppressWarnings("deprecation")
    static Object keyEventOf(android.content.Intent i) {
        try {
            if (android.os.Build.VERSION.SDK_INT >= 33) return i.getParcelableExtra(android.content.Intent.EXTRA_KEY_EVENT, android.view.KeyEvent.class);
            return i.getParcelableExtra(android.content.Intent.EXTRA_KEY_EVENT);
        } catch (Throwable t) { return null; }
    }
    @Override public void onPlayerInteractionFinished(MediaSession s, MediaSession.ControllerInfo c, androidx.media3.common.Player.Commands cmds) { d.onPlayerInteractionFinished(s, c, cmds); }

    @Override public ListenableFuture<LibraryResult<MediaItem>> onGetLibraryRoot(MediaLibrarySession s, MediaSession.ControllerInfo c, @Nullable LibraryParams p) { return d.onGetLibraryRoot(s, c, p); }
    @Override public ListenableFuture<LibraryResult<MediaItem>> onGetItem(MediaLibrarySession s, MediaSession.ControllerInfo c, String id) { return d.onGetItem(s, c, id); }
    @Override public ListenableFuture<LibraryResult<ImmutableList<MediaItem>>> onGetChildren(MediaLibrarySession s, MediaSession.ControllerInfo c, String parent, int page, int size, @Nullable LibraryParams p) { return d.onGetChildren(s, c, parent, page, size, p); }
    @Override public ListenableFuture<LibraryResult<Void>> onSubscribe(MediaLibrarySession s, MediaSession.ControllerInfo c, String parent, @Nullable LibraryParams p) { return d.onSubscribe(s, c, parent, p); }
    @Override public ListenableFuture<LibraryResult<Void>> onUnsubscribe(MediaLibrarySession s, MediaSession.ControllerInfo c, String parent) { return d.onUnsubscribe(s, c, parent); }
    @Override public ListenableFuture<LibraryResult<Void>> onSearch(MediaLibrarySession s, MediaSession.ControllerInfo c, String query, @Nullable LibraryParams p) { return d.onSearch(s, c, query, p); }
    @Override public ListenableFuture<LibraryResult<ImmutableList<MediaItem>>> onGetSearchResult(MediaLibrarySession s, MediaSession.ControllerInfo c, String query, int page, int size, @Nullable LibraryParams p) { return d.onGetSearchResult(s, c, query, page, size, p); }
}
