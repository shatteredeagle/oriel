// SPDX-License-Identifier: MIT
// Run: packaging/android/test/run.sh
package org.oriel;

public class AccessPolicyTest {
    static int fails = 0;
    static void check(boolean ok, String what) { if (!ok) { fails++; System.out.println("FAIL: " + what); } }

    static boolean t(String pkg) { return AccessPolicy.trusted(pkg, "org.oriel.app", false, false, false, false); }

    public static void main(String[] a) {
        check(t("org.oriel.app"), "own package");
        check(t("com.google.android.projection.gearhead"), "Android Auto");
        check(t("com.google.android.googlequicksearchbox"), "Assistant");
        check(t("com.android.systemui"), "system UI");
        check(t("android"), "framework");
        // prefixes are not trusted any more
        check(!t("com.google.android.projection.gearhead.evil"), "gearhead prefix");
        check(!t("android.auto"), "android.auto exact");
        check(!t("android.auto.evil"), "android.auto prefix");
        check(!t("org.oriel.evil"), "org.oriel prefix outside debug builds");
        check(!t("com.example.sideloaded"), "random app");
        check(!AccessPolicy.trusted(null, "org.oriel.app", false, false, false, false), "null package");
        // what the platform vouches for
        check(AccessPolicy.trusted("com.example.x", "org.oriel.app", true, false, false, false), "system uid");
        check(AccessPolicy.trusted("com.example.x", "org.oriel.app", false, true, false, false), "Auto companion");
        check(AccessPolicy.trusted("com.example.x", "org.oriel.app", false, false, true, false), "platform trusted");
        // debug builds
        check(AccessPolicy.trusted("org.oriel.test", "org.oriel.app", false, false, false, true), "debug org.oriel.*");
        check(AccessPolicy.trusted(AccessPolicy.MEDIA_CONTROLLER_TEST, "org.oriel.app", false, false, false, true), "debug controller test");
        check(!AccessPolicy.trusted(AccessPolicy.MEDIA_CONTROLLER_TEST, "org.oriel.app", false, false, false, false), "controller test, release");
        if (fails > 0) { System.out.println(fails + " failure(s)"); System.exit(1); }
        System.out.println("AccessPolicyTest ok");
    }
}
