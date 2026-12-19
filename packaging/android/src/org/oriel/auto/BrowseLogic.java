// SPDX-License-Identifier: MIT
package org.oriel.auto;

import java.text.Normalizer;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Comparator;
import java.util.List;
import java.util.Locale;

/**
 * The Android-free rules of the car browse tree (design section 16): root hints, offline policy, paging, the title
 * search that runs from the snapshot while the core is not ready, and picking what to play. Everything here is unit
 * tested on a plain JDK (packaging/android/test/AutoLogicTest.java); {@code LibraryCallback} only adapts it to Media3.
 */
public final class BrowseLogic {
    private BrowseLogic() {}

    // Virtual parent ids the snapshot does not hold (they are slices of real nodes).
    public static final String ROOT_RECENT = "root:recent";     // root hint EXTRA_RECENT / EXTRA_SUGGESTED
    public static final String ROOT_OFFLINE = "root:offline";   // root hint EXTRA_OFFLINE
    public static final String TAB_CONTINUE = "tab:continue";
    public static final String TAB_DOWNLOADS = "tab:downloads";

    /** Messages shown to the driver (design 16.5 and 16.7). Short, plain, no instruction to look at the phone while driving. */
    public static final String MSG_SIGN_IN = "Sign in to Oriel on your phone. Only look at your phone when it is safe to do so.";
    public static final String MSG_NO_LIBRARY = "Your library is not loaded yet. Open Oriel on your phone when it is safe to do so.";
    public static final String MSG_LOADING = "Oriel is still starting. Try again in a moment.";
    public static final String MSG_NOTHING_TO_PLAY = "There is nothing to play yet. Choose an audiobook.";
    public static final String MSG_OFFLINE_NOT_DOWNLOADED = "This audiobook is not downloaded and there is no connection.";
    public static final String MSG_UNKNOWN_ITEM = "That item is no longer in your library.";
    public static String msgNoMatch(String query) { return "No audiobook found for \"" + query + "\"."; }

    // ---- root hints ----------------------------------------------------------------------------------

    /** What the controller asked for at the root (read the values, not the presence of the keys). */
    public static final class RootHints {
        public final int limit;            // maximum number of root children (default 4: the tabs)
        public final boolean browsableOnly;
        public final boolean offline, recent, suggested;
        public RootHints(int limit, boolean browsableOnly, boolean offline, boolean recent, boolean suggested) {
            this.limit = limit > 0 ? limit : 4; this.browsableOnly = browsableOnly;
            this.offline = offline; this.recent = recent; this.suggested = suggested;
        }
        public static RootHints defaults() { return new RootHints(4, true, false, false, false); }
    }

    /** The id of the root node to answer a getLibraryRoot with. Offline wins over recent; recent and suggested are the same. */
    public static String rootNodeFor(RootHints h) {
        if (h.offline) return ROOT_OFFLINE;
        if (h.recent || h.suggested) return ROOT_RECENT;
        return BrowseSnapshot.ROOT;
    }

    /**
     * The children of a node including the virtual ones; null for an unknown id. Root children are trimmed to the
     * hinted limit (the tabs are in priority order, so Continue Listening survives the smallest limits).
     */
    public static List<BrowseSnapshot.Item> children(BrowseSnapshot s, String parentId, int rootLimit) {
        if (ROOT_RECENT.equals(parentId)) {
            List<BrowseSnapshot.Item> c = s.children(TAB_CONTINUE);
            if (c == null) return null;
            return new ArrayList<>(c.subList(0, Math.min(1, c.size())));
        }
        if (ROOT_OFFLINE.equals(parentId)) {
            BrowseSnapshot.Item t = s.find(TAB_DOWNLOADS);
            return t == null ? null : Collections.singletonList(t);
        }
        List<BrowseSnapshot.Item> c = s.children(parentId);
        if (c == null) return null;
        if (BrowseSnapshot.ROOT.equals(parentId) && rootLimit > 0 && c.size() > rootLimit) return new ArrayList<>(c.subList(0, rootLimit));
        return c;
    }

    /** One page of a list. Media3 passes pageSize Integer.MAX_VALUE when the controller does not page. */
    public static <T> List<T> page(List<T> all, int page, int pageSize) {
        if (page < 0 || pageSize <= 0) return Collections.emptyList();
        long from = (long) page * pageSize;
        if (from >= all.size()) return Collections.emptyList();
        long to = Math.min((long) all.size(), from + pageSize);
        return all.subList((int) from, (int) to);
    }

    // ---- ids -----------------------------------------------------------------------------------------

    public static String bookMediaId(String bookId) { return BrowseSnapshot.BOOK_PREFIX + bookId; }

    /** The book id of a media id ("book:abc" gives "abc"), or null when the id is not a book. */
    public static String bookIdOf(String mediaId) {
        if (mediaId == null || !mediaId.startsWith(BrowseSnapshot.BOOK_PREFIX) || mediaId.length() == BrowseSnapshot.BOOK_PREFIX.length()) return null;
        return mediaId.substring(BrowseSnapshot.BOOK_PREFIX.length());
    }

    /** The content:// uri of a cover (served by CoverProvider, authority "<applicationId>.covers"). */
    public static String coverUri(String applicationId, String bookId) {
        return "content://" + applicationId + ".covers/" + percentEncode(bookId);
    }

    static String percentEncode(String s) {
        StringBuilder b = new StringBuilder();
        for (byte x : s.getBytes(java.nio.charset.StandardCharsets.UTF_8)) {
            int c = x & 0xff;
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') b.append((char) c);
            else b.append('%').append(String.format(Locale.ROOT, "%02X", c));
        }
        return b.toString();
    }

    // ---- search over the snapshot (the fallback while the core is not ready) --------------------------------

    /** Lower case, diacritics removed, runs of non letters and digits collapsed to one space, trimmed (as foldText in C++). */
    public static String fold(String s) {
        if (s == null) return "";
        String d = Normalizer.normalize(s, Normalizer.Form.NFD);
        StringBuilder b = new StringBuilder(d.length());
        boolean space = true;
        for (int i = 0; i < d.length(); i++) {
            char c = d.charAt(i);
            if (Character.getType(c) == Character.NON_SPACING_MARK) continue;
            if (Character.isLetterOrDigit(c)) { b.append(Character.toLowerCase(c)); space = false; }
            else if (!space) { b.append(' '); space = true; }
        }
        int n = b.length();
        if (n > 0 && b.charAt(n - 1) == ' ') b.setLength(n - 1);
        return b.toString();
    }

    /** A ranked match, from the core (field names title|author|series|narrator|mixed) or from the snapshot fallback. */
    public static final class Hit {
        public final String bookId, title, author, field;
        public final int score;
        public Hit(String bookId, String title, String author, String field, int score) {
            this.bookId = bookId; this.title = title == null ? "" : title; this.author = author == null ? "" : author;
            this.field = field; this.score = score;
        }
    }

    /**
     * The snapshot fallback of the core's ranked search, with the fields the snapshot has (title and author). Same
     * scale as catalog_search.cpp: exact title 1000, title prefix 800, every word starting a title word 600, title
     * contains 500, author 400. Ties: unfinished before finished, in progress first, then title. Limits (documented in
     * design 16.4): no series or narrator, no ebook-only filtering needed (the tree has none).
     */
    public static List<Hit> searchSnapshot(BrowseSnapshot s, String query, int limit) {
        final String q = fold(query);
        List<Hit> out = new ArrayList<>();
        if (q.isEmpty()) return out;
        final String[] words = q.split(" ");
        List<BrowseSnapshot.Item> books = s.allBooks();
        final List<int[]> keyed = new ArrayList<>();   // {score, index}
        for (int i = 0; i < books.size(); i++) {
            BrowseSnapshot.Item b = books.get(i);
            String t = fold(b.title), a = fold(b.sub);
            int score = 0;
            if (t.equals(q)) score = 1000;
            else if (t.startsWith(q)) score = 800;
            else if (allWordsStart(t, words)) score = 600;
            else if (t.contains(q)) score = 500;
            else if (a.contains(q)) score = 400;
            else if (allWordsStart(t + " " + a, words)) score = 100;
            if (score > 0) keyed.add(new int[] {score, i});
        }
        final List<BrowseSnapshot.Item> bk = books;
        Collections.sort(keyed, new Comparator<int[]>() {
            @Override public int compare(int[] x, int[] y) {
                if (x[0] != y[0]) return y[0] - x[0];
                BrowseSnapshot.Item p = bk.get(x[1]), r = bk.get(y[1]);
                int cp = rank(p), cr = rank(r);
                if (cp != cr) return cp - cr;
                int ct = fold(p.title).compareTo(fold(r.title));
                return ct != 0 ? ct : p.id.compareTo(r.id);
            }
        });
        for (int[] k : keyed) {
            if (limit > 0 && out.size() >= limit) break;
            BrowseSnapshot.Item b = books.get(k[1]);
            out.add(new Hit(b.bookId(), b.title, b.sub, k[0] == 400 ? "author" : k[0] >= 500 ? "title" : "mixed", k[0]));
        }
        return out;
    }

    private static int rank(BrowseSnapshot.Item b) { return b.state == 1 ? 0 : b.state == 0 ? 1 : 2; }   // in progress, new, finished

    private static boolean allWordsStart(String text, String[] words) {
        for (String w : words) {
            boolean ok = false;
            for (String t : text.split(" ")) if (t.startsWith(w)) { ok = true; break; }
            if (!ok) return false;
        }
        return true;
    }

    /** The snapshot items for a hit list, in order, dropping ids the tree does not know. */
    public static List<BrowseSnapshot.Item> itemsFor(BrowseSnapshot s, List<Hit> hits) {
        List<BrowseSnapshot.Item> out = new ArrayList<>();
        for (Hit h : hits) {
            BrowseSnapshot.Item it = s.find(bookMediaId(h.bookId));
            if (it != null) out.add(it);
        }
        return out;
    }

    // ---- what to play ---------------------------------------------------------------------------------

    /**
     * Empty voice query ("play an audiobook", design 16.4): the last played book, else the head of Continue Listening,
     * else null (an error message). Offline, only a downloaded book qualifies; the Downloads tab is the last resort.
     * `lastPlayedId` may be null. Returns a bare book id.
     */
    public static String emptyQueryTarget(BrowseSnapshot s, String lastPlayedId, boolean offline) {
        if (lastPlayedId != null && !lastPlayedId.isEmpty()) {
            if (!offline) return lastPlayedId;
            BrowseSnapshot.Item it = s == null ? null : s.find(bookMediaId(lastPlayedId));
            if (it != null && it.downloaded) return lastPlayedId;   // offline: a book the tree does not know as downloaded is skipped
        }
        if (s == null) return null;
        List<BrowseSnapshot.Item> c = s.children(TAB_CONTINUE);
        if (c != null) for (BrowseSnapshot.Item b : c) if (b.isBook() && (!offline || b.downloaded)) return b.bookId();
        return offline ? firstDownloaded(s) : null;
    }

    private static String firstDownloaded(BrowseSnapshot s) {
        if (s == null) return null;
        List<BrowseSnapshot.Item> c = s.children(TAB_DOWNLOADS);
        if (c != null) for (BrowseSnapshot.Item b : c) if (b.isBook() && b.downloaded) return b.bookId();
        return null;
    }

    /** The book to play for a ranked search: the top hit (the ranking already puts unfinished and in-progress volumes first). */
    public static String pickForVoice(List<Hit> hits) { return hits.isEmpty() ? null : hits.get(0).bookId; }

    /**
     * The book to play when a controller asks to play a folder (a tab, series, author, bucket): the first unfinished
     * book under it, else its first book; folders are searched depth first, three levels at most. Null: none.
     */
    public static String firstBookUnder(BrowseSnapshot s, String folderId) {
        BrowseSnapshot.Item first = firstBook(s, folderId, 0, false);
        return first == null ? null : first.bookId();
    }

    private static BrowseSnapshot.Item firstBook(BrowseSnapshot s, String id, int depth, boolean any) {
        List<BrowseSnapshot.Item> c = children(s, id, 0);
        if (c == null || depth > 3) return null;
        BrowseSnapshot.Item firstAny = null;
        for (BrowseSnapshot.Item it : c) {
            if (it.isBook()) {
                if (it.state != 2) return it;
                if (firstAny == null) firstAny = it;
            } else if (it.browsable) {
                BrowseSnapshot.Item sub = firstBook(s, it.id, depth + 1, any);
                if (sub != null && sub.state != 2) return sub;
                if (firstAny == null) firstAny = sub;
            }
        }
        return firstAny;
    }
}
