// SPDX-License-Identifier: MIT
package org.oriel.auto;

import java.util.List;
import java.util.Map;

/** Pure logic of the download service (no Android types, covered by test/DownloadLogicTest.java). */
public final class DownloadLogic {
    private DownloadLogic() {}

    /**
     * True when downloads/index.json (DownloadManager) lists a book that still has to be fetched: queued, downloading or
     * waiting for its plan. Paused, failed and done books do not count (a paused book is the user's choice).
     */
    public static boolean hasWork(String indexJson) {
        if (indexJson == null || indexJson.length() < 3) return false;
        try {
            Object root = MiniJson.parse(indexJson);
            if (!(root instanceof Map)) return false;
            Object books = ((Map<?, ?>) root).get("books");
            if (!(books instanceof List)) return false;
            for (Object o : (List<?>) books) {
                if (!(o instanceof Map)) continue;
                Map<?, ?> b = (Map<?, ?>) o;
                Object st0 = b.get("state");
                String st = st0 instanceof String ? (String) st0 : "queued";
                if (Boolean.TRUE.equals(b.get("planPending")) && !"paused".equals(st)) return true;
                if ("queued".equals(st) || "downloading".equals(st)) return true;
            }
        } catch (Exception e) { /* unreadable: no work known */ }
        return false;
    }

    public static int percent(double fraction) { return (int) Math.max(0, Math.min(100, Math.round(fraction * 100))); }
}
