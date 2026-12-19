// SPDX-License-Identifier: MIT
package org.oriel;

import android.os.Bundle;
import androidx.annotation.Nullable;
import androidx.media3.common.MediaItem;
import androidx.media3.common.MediaMetadata;
import androidx.media3.session.LibraryResult;
import androidx.media3.session.MediaLibraryService;
import androidx.media3.session.MediaLibraryService.LibraryParams;
import androidx.media3.session.MediaLibraryService.MediaLibrarySession;
import androidx.media3.session.MediaSession;
import com.google.common.collect.ImmutableList;
import com.google.common.util.concurrent.Futures;
import com.google.common.util.concurrent.ListenableFuture;

/**
 * Minimal browse callback for A2: a root with no children, so a controller (Android Auto, the
 * system UI) can connect and control the playing book. A3 replaces the children with the snapshot
 * reader, voice search and package validation (design section 16).
 */
final class LibraryCallback implements MediaLibrarySession.Callback {
    static final String ROOT_ID = "tab:root";

    @Override
    public ListenableFuture<LibraryResult<MediaItem>> onGetLibraryRoot(
            MediaLibrarySession session, MediaSession.ControllerInfo browser, @Nullable LibraryParams params) {
        MediaItem root = new MediaItem.Builder().setMediaId(ROOT_ID)
            .setMediaMetadata(new MediaMetadata.Builder().setIsBrowsable(true).setIsPlayable(false)
                .setMediaType(MediaMetadata.MEDIA_TYPE_FOLDER_MIXED).build()).build();
        return Futures.immediateFuture(LibraryResult.ofItem(root, params));
    }

    @Override
    public ListenableFuture<LibraryResult<MediaItem>> onGetItem(
            MediaLibrarySession session, MediaSession.ControllerInfo browser, String mediaId) {
        return Futures.immediateFuture(LibraryResult.ofError(LibraryResult.RESULT_ERROR_BAD_VALUE));
    }

    @Override
    public ListenableFuture<LibraryResult<ImmutableList<MediaItem>>> onGetChildren(
            MediaLibrarySession session, MediaSession.ControllerInfo browser, String parentId,
            int page, int pageSize, @Nullable LibraryParams params) {
        return Futures.immediateFuture(LibraryResult.ofItemList(ImmutableList.<MediaItem>of(), params));
    }
}
