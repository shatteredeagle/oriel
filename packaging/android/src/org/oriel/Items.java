// SPDX-License-Identifier: MIT
package org.oriel;

import android.net.Uri;
import android.os.Bundle;
import androidx.media3.common.MediaItem;
import androidx.media3.common.MediaMetadata;
import androidx.media3.session.MediaConstants;
import org.oriel.auto.BrowseLogic;
import org.oriel.auto.BrowseSnapshot;
import org.oriel.auto.BrowseSnapshot.Item;
import org.oriel.core.CoreHost;

/**
 * Builds the Media3 items the car sees (design 16.3 and 16.6): metadata, content-style hints, completion and download
 * extras, and the cover uri that CoverProvider serves. No tokens, no http urls.
 */
final class Items {
    private Items() {}

    static MediaItem toMediaItem(String appId, Item it) {
        MediaMetadata.Builder md = new MediaMetadata.Builder().setTitle(it.title).setIsBrowsable(it.browsable).setIsPlayable(!it.browsable);
        Bundle ex = new Bundle();
        if (it.isBook()) {
            md.setMediaType(MediaMetadata.MEDIA_TYPE_AUDIO_BOOK);
            if (!it.sub.isEmpty()) { md.setArtist(it.sub); md.setSubtitle(it.sub); }
            if (it.durSec > 0) md.setDurationMs(it.durSec * 1000L);
            md.setArtworkUri(Uri.parse(BrowseLogic.coverUri(appId, it.bookId())));
            ex.putInt(MediaConstants.EXTRAS_KEY_COMPLETION_STATUS, it.state == 2 ? MediaConstants.EXTRAS_VALUE_COMPLETION_STATUS_FULLY_PLAYED
                : it.state == 1 ? MediaConstants.EXTRAS_VALUE_COMPLETION_STATUS_PARTIALLY_PLAYED : MediaConstants.EXTRAS_VALUE_COMPLETION_STATUS_NOT_PLAYED);
            if (it.state == 1) ex.putDouble(MediaConstants.EXTRAS_KEY_COMPLETION_PERCENTAGE, Math.max(0, Math.min(1000, it.pctMille)) / 1000.0);
            ex.putLong(MediaConstants.EXTRAS_KEY_DOWNLOAD_STATUS, it.downloaded ? MediaConstants.EXTRAS_VALUE_STATUS_DOWNLOADED : MediaConstants.EXTRAS_VALUE_STATUS_NOT_DOWNLOADED);
        } else {
            md.setMediaType(MediaMetadata.MEDIA_TYPE_FOLDER_MIXED);
            if (it.count > 0) md.setSubtitle(it.count == 1 ? "1 item" : it.count + " items");
            // Style hints on a folder apply to its children: lists by default, covers as a grid where they matter.
            ex.putInt(MediaConstants.EXTRAS_KEY_CONTENT_STYLE_BROWSABLE, MediaConstants.EXTRAS_VALUE_CONTENT_STYLE_LIST_ITEM);
            boolean grid = it.id.equals("tab:recent") || it.id.startsWith("series:") || it.id.startsWith("author:");
            ex.putInt(MediaConstants.EXTRAS_KEY_CONTENT_STYLE_PLAYABLE, grid ? MediaConstants.EXTRAS_VALUE_CONTENT_STYLE_GRID_ITEM : MediaConstants.EXTRAS_VALUE_CONTENT_STYLE_LIST_ITEM);
        }
        md.setExtras(ex);
        return new MediaItem.Builder().setMediaId(it.id).setMediaMetadata(md.build()).build();
    }

    /** A book known only from the last-played record (outside the capped tree). */
    static MediaItem fromLastPlayed(String appId, CoreHost.LastPlayed lp) {
        return book(appId, lp.bookId, lp.title, lp.author, Math.round(lp.durationSec));
    }

    /** A search hit: the tree item when the tree has the book (richer: progress, download), else the hit's own fields. */
    static MediaItem fromHit(String appId, BrowseSnapshot snap, BrowseLogic.Hit h) {
        Item it = snap == null ? null : snap.find(BrowseLogic.bookMediaId(h.bookId));
        return it != null ? toMediaItem(appId, it) : book(appId, h.bookId, h.title, h.author, 0);
    }

    static MediaItem bare(String appId, String bookId) { return book(appId, bookId, "", "", 0); }

    private static MediaItem book(String appId, String bookId, String title, String author, long durSec) {
        MediaMetadata.Builder md = new MediaMetadata.Builder().setTitle(title).setIsBrowsable(false).setIsPlayable(true)
            .setMediaType(MediaMetadata.MEDIA_TYPE_AUDIO_BOOK).setArtworkUri(Uri.parse(BrowseLogic.coverUri(appId, bookId)));
        if (author != null && !author.isEmpty()) { md.setArtist(author); md.setSubtitle(author); }
        if (durSec > 0) md.setDurationMs(durSec * 1000);
        return new MediaItem.Builder().setMediaId(BrowseLogic.bookMediaId(bookId)).setMediaMetadata(md.build()).build();
    }
}
