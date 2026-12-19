// SPDX-License-Identifier: MIT
package org.oriel.auto;

import java.io.File;

/**
 * Holds the parsed browse snapshot and re-reads it when the file changes (size or modification time), so a rewrite by
 * the core shows up on the next call without any signalling. Thread safe. A failed read keeps the previous good
 * snapshot only when the file still exists but is momentarily unreadable; a deleted file clears it.
 */
public final class SnapshotStore {
    private final File file;
    private BrowseSnapshot.Loaded cur;
    private long mtime = -1, length = -1;

    public SnapshotStore(File file) { this.file = file; }

    /** The current state of the file: never null. Cheap when nothing changed (one stat call). */
    public synchronized BrowseSnapshot.Loaded get() {
        long m = file.lastModified(), l = file.length();
        if (cur != null && m == mtime && l == length) return cur;
        BrowseSnapshot.Loaded n = BrowseSnapshot.load(file);
        if (n.status == BrowseSnapshot.Status.UNREADABLE && cur != null && cur.status == BrowseSnapshot.Status.OK) return cur;
        cur = n; mtime = m; length = l;
        return cur;
    }

    /** The snapshot or null (any non-OK status). */
    public BrowseSnapshot snapshot() { return get().snapshot; }

    public synchronized void invalidate() { cur = null; mtime = -1; length = -1; }

    public File file() { return file; }
}
