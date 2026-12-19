// SPDX-License-Identifier: MIT
package org.oriel;

import android.content.Context;
import org.oriel.core.CoreHost;

/** One call site for "the core must be running" so DownloadService and the resume job read the same. */
final class CoreHostBridge {
    private CoreHostBridge() {}
    static void ensure(Context c) { CoreHost.ensureStarted(c); }
}
