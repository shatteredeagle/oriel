// SPDX-License-Identifier: MIT
package org.oriel.auto;

import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Collections;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/**
 * The Android Auto browse tree, read from browse.json (docs/mobile/browse-snapshot.md, format version 1). Pure Java
 * and Qt-free: it is what answers the car before the core has started. Immutable once built. A reader never sees a
 * half-written file (the core renames a finished temp file into place), but a corrupt or foreign file still must not
 * crash the service: {@link #load} reports a {@link Status} instead of throwing.
 */
public final class BrowseSnapshot {
    public static final int VERSION = 1;
    public static final String ROOT = "root";
    public static final String BOOK_PREFIX = "book:";
    /** A hard cap on the file read, far above the real size (a few hundred KB for a large library). */
    static final long MAX_BYTES = 32L * 1024 * 1024;

    public enum Status { OK, MISSING, UNREADABLE, CORRUPT, UNSUPPORTED_VERSION }

    /** One tree entry. Book fields are meaningful only when {@link #isBook()}; folder fields when {@link #browsable}. */
    public static final class Item {
        public final String id, title, sub;
        public final boolean browsable;
        public final int count;        // folders: number of children
        public final int durSec;       // books
        public final int state;        // books: 0 not played, 1 partially, 2 fully
        public final int pctMille;     // books: progress 0..1000
        public final boolean downloaded;

        Item(String id, String title, String sub, boolean browsable, int count, int durSec, int state, int pctMille, boolean dl) {
            this.id = id; this.title = title; this.sub = sub; this.browsable = browsable; this.count = count;
            this.durSec = durSec; this.state = state; this.pctMille = pctMille; this.downloaded = dl;
        }
        public boolean isBook() { return id.startsWith(BOOK_PREFIX); }
        public String bookId() { return isBook() ? id.substring(BOOK_PREFIX.length()) : null; }
    }

    private final long generatedAt;
    private final Map<String, String> titles;
    private final Map<String, List<Item>> nodes;
    private Map<String, Item> index;       // id -> item, built on first use (the first child list that mentions it)
    private List<Item> books;              // every distinct book, tree order

    private BrowseSnapshot(long generatedAt, Map<String, String> titles, Map<String, List<Item>> nodes) {
        this.generatedAt = generatedAt; this.titles = titles; this.nodes = nodes;
    }

    /** Result of a read: the snapshot when {@link #status} is OK, otherwise null and a status saying why. */
    public static final class Loaded {
        public final Status status;
        public final BrowseSnapshot snapshot;
        public final String detail;
        Loaded(Status st, BrowseSnapshot s, String d) { status = st; snapshot = s; detail = d; }
    }

    public static Loaded load(File f) {
        if (f == null || !f.isFile()) return new Loaded(Status.MISSING, null, "no file");
        long len = f.length();
        if (len > MAX_BYTES) return new Loaded(Status.CORRUPT, null, "file too large: " + len);
        String text;
        try (FileInputStream in = new FileInputStream(f)) {
            text = new String(readAll(in), StandardCharsets.UTF_8);
        } catch (IOException e) {
            return new Loaded(Status.UNREADABLE, null, e.getClass().getSimpleName());
        }
        return parse(text);
    }

    private static byte[] readAll(FileInputStream in) throws IOException {
        java.io.ByteArrayOutputStream out = new java.io.ByteArrayOutputStream(64 * 1024);
        byte[] buf = new byte[64 * 1024];
        int n;
        while ((n = in.read(buf)) > 0) out.write(buf, 0, n);
        return out.toByteArray();
    }

    @SuppressWarnings("unchecked")
    public static Loaded parse(String text) {
        Object root;
        try { root = MiniJson.parse(text); }
        catch (MiniJson.ParseException e) { return new Loaded(Status.CORRUPT, null, e.getMessage()); }
        if (!(root instanceof Map)) return new Loaded(Status.CORRUPT, null, "not an object");
        Map<String, Object> o = (Map<String, Object>) root;
        Object ver = o.get("version");
        if (!(ver instanceof Double)) return new Loaded(Status.CORRUPT, null, "no version");
        if (((Double) ver).intValue() != VERSION) return new Loaded(Status.UNSUPPORTED_VERSION, null, "version " + ver);
        Object ns = o.get("nodes");
        if (!(ns instanceof Map)) return new Loaded(Status.CORRUPT, null, "no nodes");
        Map<String, List<Item>> nodes = new HashMap<>();
        Map<String, String> titles = new HashMap<>();
        for (Map.Entry<String, Object> e : ((Map<String, Object>) ns).entrySet()) {
            if (!(e.getValue() instanceof Map)) return new Loaded(Status.CORRUPT, null, "node " + e.getKey());
            Map<String, Object> node = (Map<String, Object>) e.getValue();
            Object arr = node.get("items");
            if (!(arr instanceof List)) return new Loaded(Status.CORRUPT, null, "items of " + e.getKey());
            List<Item> items = new ArrayList<>();
            for (Object it : (List<Object>) arr) {
                Item item = item(it);
                if (item == null) return new Loaded(Status.CORRUPT, null, "item in " + e.getKey());
                items.add(item);
            }
            nodes.put(e.getKey(), Collections.unmodifiableList(items));
            Object t = node.get("title");
            if (t instanceof String) titles.put(e.getKey(), (String) t);
        }
        if (!nodes.containsKey(ROOT)) return new Loaded(Status.CORRUPT, null, "no root");
        long at = o.get("generatedAt") instanceof Double ? ((Double) o.get("generatedAt")).longValue() : 0;
        return new Loaded(Status.OK, new BrowseSnapshot(at, titles, nodes), "");
    }

    @SuppressWarnings("unchecked")
    private static Item item(Object o) {
        if (!(o instanceof Map)) return null;
        Map<String, Object> m = (Map<String, Object>) o;
        Object id = m.get("id"), title = m.get("title");
        if (!(id instanceof String) || ((String) id).isEmpty() || !(title instanceof String)) return null;
        return new Item((String) id, (String) title, m.get("sub") instanceof String ? (String) m.get("sub") : "",
            Boolean.TRUE.equals(m.get("browsable")), num(m, "count"), num(m, "dur"), num(m, "state"), num(m, "pct"),
            Boolean.TRUE.equals(m.get("dl")));
    }

    private static int num(Map<String, Object> m, String k) {
        Object v = m.get(k);
        return v instanceof Double ? ((Double) v).intValue() : 0;
    }

    public long generatedAt() { return generatedAt; }

    /** The children of a node, or null when there is no such node (an error result, not an empty list). */
    public List<Item> children(String parentId) { return nodes.get(parentId); }

    public String title(String nodeId) { return titles.get(nodeId); }

    public List<Item> root() { return nodes.get(ROOT); }

    /** An item by media id (a tab, folder or book), or null. */
    public synchronized Item find(String id) {
        if (index == null) buildIndex();
        return index.get(id);
    }

    /** Every distinct book in the tree, in tree order (used for the title fallback search). */
    public synchronized List<Item> allBooks() {
        if (index == null) buildIndex();
        return books;
    }

    private void buildIndex() {
        Map<String, Item> idx = new HashMap<>();
        List<Item> bs = new ArrayList<>();
        // Walk from the root so tree order decides which duplicate wins; then pick up any unreachable node too.
        List<String> order = new ArrayList<>();
        order.add(ROOT);
        for (String k : nodes.keySet()) if (!k.equals(ROOT)) order.add(k);
        for (String k : order) {
            for (Item it : nodes.get(k)) {
                if (!idx.containsKey(it.id)) {
                    idx.put(it.id, it);
                    if (it.isBook()) bs.add(it);
                }
            }
        }
        index = idx;
        books = Collections.unmodifiableList(bs);
    }
}
