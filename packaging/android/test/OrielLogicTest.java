// SPDX-License-Identifier: MIT
// Desktop test of the pure Java logic (ChapterTimeline, UrlAuth). Run: packaging/android/test/run.sh
import org.oriel.ActionLogic;
import org.oriel.ChapterTimeline;
import org.oriel.SigFormat;
import org.oriel.UrlAuth;

public class OrielLogicTest {
    static int failed = 0;
    static void check(boolean ok, String what) {
        if (!ok) { failed++; System.out.println("FAIL: " + what); } else System.out.println("ok:   " + what);
    }

    public static void main(String[] a) {
        ChapterTimeline t = new ChapterTimeline(
            new String[] {"One", "Two", "Three"},
            new double[] {0, 100, 250},
            new double[] {100, 0, 0},          // missing ends are taken from the next start / book length
            400);
        java.util.Map<String, String> rp = UrlAuth.requestProperties("tok", "abc.access", "s3cret");
        check("Bearer tok".equals(rp.get("Authorization")) && "abc.access".equals(rp.get("CF-Access-Client-Id")) && "s3cret".equals(rp.get("CF-Access-Client-Secret")), "request properties carry bearer and Access headers");
        java.util.Map<String, String> gw = UrlAuth.requestProperties("tok", "", "", "sess.mac");
        check("sess.mac".equals(gw.get("X-Oriel-Session")) && "Bearer tok".equals(gw.get("Authorization")) && gw.size() == 2, "gateway session goes in a header");
        check(UrlAuth.requestProperties(null, "", "", "").isEmpty() && UrlAuth.requestProperties(null, "", "", null).isEmpty(), "no gateway session: no header");
        check(SigFormat.derToRaw(new byte[] {0x30, 0x08, 0x02, 0x02, 0x00, (byte) 0x81, 0x02, 0x02, 0x00, 0x05}, 4) != null
            && java.util.Arrays.equals(SigFormat.derToRaw(new byte[] {0x30, 0x08, 0x02, 0x02, 0x00, (byte) 0x81, 0x02, 0x02, 0x00, 0x05}, 4), new byte[] {0, 0, 0, (byte) 0x81, 0, 0, 0, 5}), "DER ECDSA signature to raw r||s (leading zero stripped, left padded)");
        check(SigFormat.derToRaw(new byte[] {0x30, 0x03, 0x02, 0x01, 0x01}, 4) == null && SigFormat.derToRaw(null, 4) == null, "malformed DER is rejected");
        check(UrlAuth.requestProperties(null, "", "").isEmpty(), "no token and no Access token: no properties");
        check(UrlAuth.requestProperties("tok", "abc.access", "").size() == 1, "half an Access token sends nothing");
        check(t.size() == 3, "three chapters");
        check(t.endSec(1) == 250 && t.endSec(2) == 400, "missing ends filled");
        check(t.indexAt(0) == 0 && t.indexAt(99.9) == 0, "index at start");
        check(t.indexAt(100) == 1 && t.indexAt(249.99) == 1 && t.indexAt(250) == 2, "boundaries");
        check(t.indexAt(9999) == 2 && t.indexAt(-5) == 0, "clamped");
        check(t.durationMs(1) == 150000, "duration ms");
        check(t.positionMs(1, 130.5) == 30500, "position in chapter");
        check(t.positionMs(1, 50) == 0 && t.positionMs(1, 9999) == 150000, "position clamped");
        check(Math.abs(t.absoluteSec(2, 5000) - 255.0) < 1e-9, "absolute from chapter position");
        check(t.windowFrom(1, 50) == 0 && t.windowTo(1, 50) == 3, "queue window small book");
        check(t.windowFrom(120, 50) == 70 && t.windowTo(120, 50) == 3, "window never exceeds size");
        ChapterTimeline empty = new ChapterTimeline(new String[0], new double[0], new double[0], 10);
        check(empty.indexAt(3) == -1 && empty.size() == 0, "empty timeline");

        String[] r = UrlAuth.split("http://h:1/api/items/x/file/1?token=abc%2Bd&x=1");
        check(r[0].equals("http://h:1/api/items/x/file/1?x=1") && "abc+d".equals(r[1]), "token moved out, others kept");
        r = UrlAuth.split("http://h/p?token=t");
        check(r[0].equals("http://h/p") && "t".equals(r[1]), "only token");
        r = UrlAuth.split("http://h/p?a=1#f");
        check(r[0].equals("http://h/p?a=1#f") && r[1] == null, "no token");
        r = UrlAuth.split("file:///data/x.m4b");
        check(r[0].equals("file:///data/x.m4b") && r[1] == null, "file url");
        r = UrlAuth.split("http://h/p?mytoken=1&token=z");
        check(r[0].equals("http://h/p?mytoken=1") && "z".equals(r[1]), "lookalike key kept");

        // car buttons (ActionLogic)
        check(ActionLogic.nextRate(1.0) == 1.25 && ActionLogic.nextRate(1.75) == 2.0 && ActionLogic.nextRate(2.0) == 1.0, "speed cycle");
        check(ActionLogic.nextRate(0.8) == 1.0 && ActionLogic.nextRate(1.3) == 1.5, "speed from an off-list rate");
        check(ActionLogic.nextSleep(0, 0, 0) == 15 && ActionLogic.nextSleep(1, 900, 15) == 30 && ActionLogic.nextSleep(1, 100, 30) == 60, "sleep cycle up");
        check(ActionLogic.nextSleep(1, 3000, 60) == -1 && ActionLogic.nextSleep(2, 0, 0) == 0, "sleep: minutes, end of chapter, off");
        check(ActionLogic.nextSleep(1, 700, 0) == 30 && ActionLogic.nextSleep(1, 5000, 0) == -1, "sleep started elsewhere picks the next option");
        check(ActionLogic.rateText(1.0).equals("1x") && ActionLogic.rateText(1.25).equals("1.25x") && ActionLogic.rateText(1.5).equals("1.5x"), "rate text");

        System.out.println(failed == 0 ? "ALL PASSED" : failed + " FAILED");
        System.exit(failed == 0 ? 0 : 1);
    }
}
