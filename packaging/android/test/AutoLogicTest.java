// SPDX-License-Identifier: MIT
// Desktop test of the Android Auto browse logic (snapshot reader, root hints, paging, offline rules, snapshot search,
// resumption target). No Android classes. Run: packaging/android/test/run.sh
import java.io.File;
import java.io.FileWriter;
import java.util.ArrayList;
import java.util.List;
import org.oriel.auto.BrowseLogic;
import org.oriel.auto.BrowseLogic.Hit;
import org.oriel.auto.BrowseSnapshot;
import org.oriel.auto.BrowseSnapshot.Item;
import org.oriel.auto.SessionProbe;
import org.oriel.auto.SnapshotStore;

public class AutoLogicTest {
    static int failed = 0;
    static void check(boolean ok, String what) {
        if (!ok) { failed++; System.out.println("FAIL: " + what); } else System.out.println("ok:   " + what);
    }

    // Shaped exactly like src/api/browse_snapshot.cpp writes it (sorted keys, compact).
    static final String SNAP = "{\"generatedAt\":1700000000000,\"nodes\":{"
        + "\"author:Terry%20Pratchett\":{\"items\":[{\"browsable\":false,\"dl\":false,\"dur\":36000,\"id\":\"book:b2\",\"pct\":0,\"state\":0,\"sub\":\"Terry Pratchett\",\"title\":\"Guards! Guards!\"}],\"title\":\"Terry Pratchett\"},"
        + "\"list:authors\":{\"items\":[{\"browsable\":true,\"count\":1,\"id\":\"author:Terry%20Pratchett\",\"title\":\"Terry Pratchett\"}],\"title\":\"Authors\"},"
        + "\"list:series\":{\"items\":[{\"browsable\":true,\"count\":2,\"id\":\"series:Discworld\",\"title\":\"Discworld\"}],\"title\":\"Series\"},"
        + "\"root\":{\"items\":["
        + "{\"browsable\":true,\"count\":2,\"id\":\"tab:continue\",\"title\":\"Continue Listening\"},"
        + "{\"browsable\":true,\"count\":3,\"id\":\"tab:recent\",\"title\":\"Recently Added\"},"
        + "{\"browsable\":true,\"count\":2,\"id\":\"tab:library\",\"title\":\"Library\"},"
        + "{\"browsable\":true,\"count\":1,\"id\":\"tab:downloads\",\"title\":\"Downloads\"}],\"title\":\"Oriel\"},"
        + "\"series:Discworld\":{\"items\":["
        + "{\"browsable\":false,\"dl\":true,\"dur\":30000,\"id\":\"book:b1\",\"pct\":1000,\"state\":2,\"sub\":\"Terry Pratchett\",\"title\":\"The Colour of Magic\"},"
        + "{\"browsable\":false,\"dl\":false,\"dur\":36000,\"id\":\"book:b2\",\"pct\":0,\"state\":0,\"sub\":\"Terry Pratchett\",\"title\":\"Guards! Guards!\"}],\"title\":\"Discworld\"},"
        + "\"tab:continue\":{\"items\":["
        + "{\"browsable\":false,\"dl\":true,\"dur\":20000,\"id\":\"book:b3\",\"pct\":250,\"state\":1,\"sub\":\"Ann Leckie\",\"title\":\"Ancillary Justice\"},"
        + "{\"browsable\":false,\"dl\":false,\"dur\":36000,\"id\":\"book:b2\",\"pct\":0,\"state\":0,\"sub\":\"Terry Pratchett\",\"title\":\"Guards! Guards!\"}],\"title\":\"Continue Listening\"},"
        + "\"tab:downloads\":{\"items\":[{\"browsable\":false,\"dl\":true,\"dur\":30000,\"id\":\"book:b1\",\"pct\":1000,\"state\":2,\"sub\":\"Terry Pratchett\",\"title\":\"The Colour of Magic\"}],\"title\":\"Downloads\"},"
        + "\"tab:library\":{\"items\":[{\"browsable\":true,\"count\":1,\"id\":\"list:series\",\"title\":\"Series\"},{\"browsable\":true,\"count\":1,\"id\":\"list:authors\",\"title\":\"Authors\"}],\"title\":\"Library\"},"
        + "\"tab:recent\":{\"items\":[{\"browsable\":false,\"dl\":false,\"dur\":1,\"id\":\"book:b4\",\"pct\":0,\"state\":0,\"title\":\"Sch\\u00f6ne Welt: \\\"Quoted\\\"\"}],\"title\":\"Recently Added\"}"
        + "},\"version\":1}";

    static BrowseSnapshot snap() {
        BrowseSnapshot.Loaded l = BrowseSnapshot.parse(SNAP);
        check(l.status == BrowseSnapshot.Status.OK, "fixture parses");
        return l.snapshot;
    }

    static File tmp(String name, String content) throws Exception {
        File f = File.createTempFile(name, ".tmp");
        f.deleteOnExit();
        try (FileWriter w = new FileWriter(f)) { w.write(content); }
        return f;
    }

    public static void main(String[] a) throws Exception {
        BrowseSnapshot s = snap();

        // ---- reader
        check(s.root().size() == 4 && s.root().get(0).id.equals("tab:continue") && s.root().get(3).id.equals("tab:downloads"), "four tabs in order");
        List<Item> cont = s.children("tab:continue");
        check(cont.size() == 2 && cont.get(0).isBook() && cont.get(0).bookId().equals("b3"), "continue lists books");
        check(cont.get(0).state == 1 && cont.get(0).pctMille == 250 && cont.get(0).downloaded && cont.get(0).durSec == 20000, "book fields");
        check(s.children("series:Discworld").size() == 2 && s.children("nope") == null, "unknown node is null, not empty");
        check(s.find("book:b4").title.equals("Schöne Welt: \"Quoted\""), "unicode and quote escapes");
        check(s.find("tab:recent").browsable && s.find("tab:recent").count == 3, "folder fields");
        check(s.allBooks().size() == 4, "distinct books across the tree (b2 appears in four lists)");
        check(s.title("tab:continue").equals("Continue Listening"), "node title");

        check(BrowseSnapshot.parse("").status == BrowseSnapshot.Status.CORRUPT, "empty text is corrupt");
        check(BrowseSnapshot.parse("{\"version\":1").status == BrowseSnapshot.Status.CORRUPT, "truncated is corrupt");
        check(BrowseSnapshot.parse("[1,2]").status == BrowseSnapshot.Status.CORRUPT, "array is corrupt");
        check(BrowseSnapshot.parse("{\"version\":2,\"nodes\":{}}").status == BrowseSnapshot.Status.UNSUPPORTED_VERSION, "version 2 rejected");
        check(BrowseSnapshot.parse("{\"version\":1,\"nodes\":{}}").status == BrowseSnapshot.Status.CORRUPT, "no root is corrupt");
        check(BrowseSnapshot.parse("{\"version\":1,\"nodes\":{\"root\":{\"items\":[{\"id\":5}]}}}").status == BrowseSnapshot.Status.CORRUPT, "bad item is corrupt");
        check(BrowseSnapshot.parse("{\"version\":1,\"nodes\":{\"root\":{\"items\":[]}}}").status == BrowseSnapshot.Status.OK, "empty root is a valid empty tree");
        StringBuilder deep = new StringBuilder();
        for (int i = 0; i < 100; i++) deep.append('[');
        check(BrowseSnapshot.parse(deep.toString()).status == BrowseSnapshot.Status.CORRUPT, "absurd nesting does not blow the stack");

        // ---- file store
        File f = tmp("browse", SNAP);
        SnapshotStore st = new SnapshotStore(f);
        check(st.get().status == BrowseSnapshot.Status.OK && st.snapshot().root().size() == 4, "store loads a file");
        BrowseSnapshot first = st.snapshot();
        check(st.snapshot() == first, "store reuses the parse when the file is unchanged");
        try (FileWriter w = new FileWriter(f)) { w.write("{\"version\":1,\"nodes\":{\"root\":{\"items\":[]}}}"); }
        f.setLastModified(f.lastModified() + 5000);
        check(st.snapshot() != first && st.snapshot().root().isEmpty(), "store reloads after a rewrite");
        try (FileWriter w = new FileWriter(f)) { w.write("garbage"); }
        f.setLastModified(f.lastModified() + 5000);
        check(st.get().status == BrowseSnapshot.Status.CORRUPT && st.snapshot() == null, "corrupt file gives a status, no snapshot");
        f.delete();
        check(st.get().status == BrowseSnapshot.Status.MISSING, "deleted file is missing");
        check(new SnapshotStore(new File("/nonexistent/browse.json")).get().status == BrowseSnapshot.Status.MISSING, "never existed is missing");

        // ---- session probe
        check(SessionProbe.isSignedIn(tmp("ini", "[server]\nurl=http://x\nusername=jesse\n")), "signed in");
        check(!SessionProbe.isSignedIn(tmp("ini", "[server]\nurl=http://x\n")), "logout keeps only the url: signed out");
        check(!SessionProbe.isSignedIn(tmp("ini", "[other]\nusername=x\n")), "username outside [server] ignored");
        check(!SessionProbe.isSignedIn(new File("/nonexistent/core-session.ini")), "no ini: signed out");

        // ---- root hints and children
        BrowseLogic.RootHints def = BrowseLogic.RootHints.defaults();
        check(def.limit == 4 && BrowseLogic.rootNodeFor(def).equals("root"), "default hints: root, limit 4");
        check(BrowseLogic.rootNodeFor(new BrowseLogic.RootHints(4, true, true, true, false)).equals(BrowseLogic.ROOT_OFFLINE), "offline wins over recent");
        check(BrowseLogic.rootNodeFor(new BrowseLogic.RootHints(0, true, false, false, true)).equals(BrowseLogic.ROOT_RECENT) && new BrowseLogic.RootHints(0, true, false, false, true).limit == 4, "suggested is recent; limit 0 means default");
        check(BrowseLogic.children(s, "root", 4).size() == 4 && BrowseLogic.children(s, "root", 2).size() == 2 && BrowseLogic.children(s, "root", 2).get(1).id.equals("tab:recent"), "root trimmed to the hinted limit");
        check(BrowseLogic.children(s, BrowseLogic.ROOT_OFFLINE, 4).size() == 1 && BrowseLogic.children(s, BrowseLogic.ROOT_OFFLINE, 4).get(0).id.equals("tab:downloads"), "offline root is Downloads only");
        check(BrowseLogic.children(s, BrowseLogic.ROOT_RECENT, 4).size() == 1 && BrowseLogic.children(s, BrowseLogic.ROOT_RECENT, 4).get(0).id.equals("book:b3"), "recent root is the head of Continue Listening");
        check(BrowseLogic.children(s, "tab:continue", 2).size() == 2, "the limit only trims the root");
        check(BrowseLogic.children(s, "nope", 4) == null, "unknown parent is null");

        // ---- paging
        List<Integer> nums = new ArrayList<>();
        for (int i = 0; i < 25; i++) nums.add(i);
        check(BrowseLogic.page(nums, 0, 10).size() == 10 && BrowseLogic.page(nums, 2, 10).size() == 5 && BrowseLogic.page(nums, 3, 10).isEmpty(), "paging slices and runs out");
        check(BrowseLogic.page(nums, 0, Integer.MAX_VALUE).size() == 25 && BrowseLogic.page(nums, 1, Integer.MAX_VALUE).isEmpty(), "no paging (MAX pageSize)");
        check(BrowseLogic.page(nums, -1, 10).isEmpty() && BrowseLogic.page(nums, 0, 0).isEmpty(), "bad page arguments are empty");
        check(BrowseLogic.page(nums, 1, Integer.MAX_VALUE / 2 + 5).isEmpty(), "page * size does not overflow");

        // ---- ids and uris
        check(BrowseLogic.bookIdOf("book:abc").equals("abc") && BrowseLogic.bookIdOf("series:x") == null && BrowseLogic.bookIdOf("book:") == null && BrowseLogic.bookIdOf(null) == null, "bookIdOf");
        check(BrowseLogic.bookMediaId("x1").equals("book:x1"), "bookMediaId round trip");
        check(BrowseLogic.coverUri("org.oriel.client", "li_abc/12").equals("content://org.oriel.client.covers/li_abc%2F12"), "cover uri encodes the id");

        // ---- search (snapshot fallback)
        check(BrowseLogic.fold("  Schöne  Welt!! ").equals("schone welt") && BrowseLogic.fold(null).isEmpty(), "fold");
        List<Hit> h = BrowseLogic.searchSnapshot(s, "guards guards", 10);
        check(h.size() == 1 && h.get(0).bookId.equals("b2") && h.get(0).score == 1000, "title with punctuation matches exactly after folding");
        h = BrowseLogic.searchSnapshot(s, "Terry Pratchett", 10);
        check(h.size() == 2 && h.get(0).field.equals("author"), "author query finds the author's books");
        check(h.get(0).bookId.equals("b2"), "unfinished before finished on ties");
        h = BrowseLogic.searchSnapshot(s, "schone", 10);
        check(h.size() == 1 && h.get(0).bookId.equals("b4"), "diacritic insensitive");
        check(BrowseLogic.searchSnapshot(s, "", 10).isEmpty() && BrowseLogic.searchSnapshot(s, "zzzz", 10).isEmpty(), "empty and unmatched queries");
        check(BrowseLogic.searchSnapshot(s, "ancillary justice", 10).get(0).score == 1000, "exact title scores 1000");
        check(BrowseLogic.searchSnapshot(s, "Terry Pratchett", 1).size() == 1, "limit honoured");
        check(BrowseLogic.pickForVoice(BrowseLogic.searchSnapshot(s, "Terry Pratchett", 5)).equals("b2") && BrowseLogic.pickForVoice(new ArrayList<Hit>()) == null, "voice picks the top hit");
        check(BrowseLogic.itemsFor(s, BrowseLogic.searchSnapshot(s, "terry", 5)).size() == 2, "hits map back to tree items");

        // ---- empty query and resumption target
        check(BrowseLogic.emptyQueryTarget(s, "b9", false).equals("b9"), "empty query resumes the last played book, even outside the tree");
        check(BrowseLogic.emptyQueryTarget(s, null, false).equals("b3"), "no last played: head of Continue Listening");
        check(BrowseLogic.emptyQueryTarget(s, "b2", true).equals("b3"), "offline: last played not downloaded, first downloaded continue item");
        check(BrowseLogic.emptyQueryTarget(s, "b1", true).equals("b1"), "offline: last played downloaded");
        check(BrowseLogic.emptyQueryTarget(null, null, false) == null, "nothing to play without a tree");
        BrowseSnapshot noCont = BrowseSnapshot.parse("{\"version\":1,\"nodes\":{\"root\":{\"items\":[]},\"tab:downloads\":{\"items\":[{\"id\":\"book:d1\",\"title\":\"D\",\"dl\":true}]}}}").snapshot;
        check(BrowseLogic.emptyQueryTarget(noCont, null, true).equals("d1") && BrowseLogic.emptyQueryTarget(noCont, null, false) == null, "offline falls back to Downloads");

        // ---- playing a folder
        check(BrowseLogic.firstBookUnder(s, "series:Discworld").equals("b2"), "series: first unfinished volume");
        check(BrowseLogic.firstBookUnder(s, "tab:library").equals("b2"), "nested folders: first unfinished book");
        check(BrowseLogic.firstBookUnder(s, "tab:downloads").equals("b1"), "all finished: the first book");
        check(BrowseLogic.firstBookUnder(s, "nope") == null, "unknown folder");

        System.out.println(failed == 0 ? "ALL OK" : failed + " FAILED");
        System.exit(failed == 0 ? 0 : 1);
    }
}
