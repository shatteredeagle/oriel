// SPDX-License-Identifier: MIT
import org.oriel.auto.DownloadLogic;

public class DownloadLogicTest {
    static int fails;
    static void check(boolean ok, String what) { if (!ok) { fails++; System.out.println("FAIL " + what); } }
    public static void main(String[] a) {
        check(!DownloadLogic.hasWork(null), "null");
        check(!DownloadLogic.hasWork(""), "empty");
        check(!DownloadLogic.hasWork("{not json"), "garbage");
        check(!DownloadLogic.hasWork("{\"version\":1,\"books\":[]}"), "no books");
        check(DownloadLogic.hasWork("{\"books\":[{\"id\":\"a\",\"state\":\"queued\"}]}"), "queued");
        check(DownloadLogic.hasWork("{\"books\":[{\"id\":\"a\",\"state\":\"done\"},{\"id\":\"b\",\"state\":\"downloading\"}]}"), "downloading");
        check(!DownloadLogic.hasWork("{\"books\":[{\"id\":\"a\",\"state\":\"done\"},{\"id\":\"b\",\"state\":\"paused\"},{\"id\":\"c\",\"state\":\"failed\"}]}"), "done paused failed");
        check(!DownloadLogic.hasWork("{\"books\":[{\"id\":\"a\",\"state\":\"paused\",\"planPending\":true}]}"), "paused wins over plan");
        check(DownloadLogic.hasWork("{\"books\":[{\"id\":\"a\",\"planPending\":true}]}"), "plan pending");
        check(DownloadLogic.percent(0.456) == 46 && DownloadLogic.percent(-1) == 0 && DownloadLogic.percent(7) == 100, "percent");
        if (fails > 0) { System.out.println(fails + " failed"); System.exit(1); }
        System.out.println("DownloadLogicTest ok");
    }
}
