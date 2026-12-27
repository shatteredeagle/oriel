// SPDX-License-Identifier: MIT
package org.oriel;

import java.io.File;
import java.nio.file.Files;

public class UpdateLogicTest {
    static int fails = 0;
    static void check(boolean ok, String what) { if (!ok) { fails++; System.out.println("FAIL: " + what); } }

    public static void main(String[] a) throws Exception {
        check(UpdateLogic.isPlayInstaller("com.android.vending"), "Play is recognised");
        check(!UpdateLogic.isPlayInstaller(null), "no installer (sideload, adb) is not Play");
        check(!UpdateLogic.isPlayInstaller("com.example.fake"), "another installer is not Play");
        check(!UpdateLogic.isPlayInstaller("com.android.vending.evil"), "prefix is not a match");

        File root = Files.createTempDirectory("upd").toFile();
        File dir = new File(root, "updates"); dir.mkdirs();
        File ok = new File(dir, "oriel-1.0.0-android-arm64-x.apk"); Files.write(ok.toPath(), new byte[]{1});
        File txt = new File(dir, "a.txt"); Files.write(txt.toPath(), new byte[]{1});
        File out = new File(root, "evil.apk"); Files.write(out.toPath(), new byte[]{1});
        File sibling = new File(root, "updates-evil"); sibling.mkdirs();
        File sib = new File(sibling, "x.apk"); Files.write(sib.toPath(), new byte[]{1});
        check(UpdateLogic.isApkInside(ok, dir), "an apk in the folder is accepted");
        check(!UpdateLogic.isApkInside(txt, dir), "a non-apk is refused");
        check(!UpdateLogic.isApkInside(out, dir), "an apk outside the folder is refused");
        check(!UpdateLogic.isApkInside(sib, dir), "a sibling folder with the same prefix is refused");
        check(!UpdateLogic.isApkInside(new File(dir, "../evil.apk"), dir), "dot-dot is refused");
        check(!UpdateLogic.isApkInside(new File(dir, "missing.apk"), dir), "a missing file is refused");
        check(!UpdateLogic.isApkInside(null, dir), "null is refused");
        if (fails > 0) System.exit(1);
        System.out.println("UpdateLogicTest ok");
    }
}
