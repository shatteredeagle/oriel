// SPDX-License-Identifier: MIT
// Run: packaging/android/test/run.sh
package org.oriel;

public class AccessPolicyTest {
    static int fails = 0;
    static void check(boolean ok, String what) { if (!ok) { fails++; System.out.println("FAIL: " + what); } }

    static boolean t(String pkg) { return AccessPolicy.trusted(pkg, "org.oriel.app", false, false, false, false, true); }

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
        check(!AccessPolicy.trusted(null, "org.oriel.app", false, false, false, false, false), "null package");
        // what the platform vouches for
        check(AccessPolicy.trusted("com.example.x", "org.oriel.app", true, false, false, false, false), "system uid");
        check(AccessPolicy.trusted("com.example.x", "org.oriel.app", false, true, false, false, false), "Auto companion");
        check(AccessPolicy.trusted("com.example.x", "org.oriel.app", false, false, true, false, false), "platform trusted");
        // debug builds
        check(AccessPolicy.trusted("org.oriel.test", "org.oriel.app", false, false, false, true, false), "debug org.oriel.*");
        check(AccessPolicy.trusted(AccessPolicy.MEDIA_CONTROLLER_TEST, "org.oriel.app", false, false, false, true, false), "debug controller test");
        check(!AccessPolicy.trusted(AccessPolicy.MEDIA_CONTROLLER_TEST, "org.oriel.app", false, false, false, false, false), "controller test, release");
        // R3S-15: a listed name alone is not enough
        check(!AccessPolicy.trusted("com.google.android.projection.gearhead", "org.oriel.app", false, false, false, false, false), "listed name, not verified");
        check(!AccessPolicy.trusted("com.google.android.carassistant", "org.oriel.app", false, false, false, false, false), "carassistant squatter");
        check(AccessPolicy.packageVerified(true, null), "system app is verified");
        check(!AccessPolicy.packageVerified(false, java.util.Arrays.asList("00ff", null)), "unknown certificate");
        check(!AccessPolicy.packageVerified(false, null), "no certificate");
        check(AccessPolicy.packageVerified(false, "com.android.vending", null), "installed by Google Play");
        check(!AccessPolicy.packageVerified(false, "com.example.sideloader", java.util.Arrays.asList("00ff")), "another installer is not enough");
        check(!AccessPolicy.packageVerified(false, null, java.util.Arrays.asList("00ff")), "no installer, unknown certificate");
        check(AccessPolicy.packageVerified(false, java.util.Arrays.asList("FDB00C43DBDE8B51CB312AA81D3B5FA17713ADB94B28F598D77F8EB89DACEEDF")), "known Google certificate");
        check(AccessPolicy.sha256Hex(new byte[0]).equals("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"), "sha256Hex");
        if (fails > 0) { System.out.println(fails + " failure(s)"); System.exit(1); }
        System.out.println("AccessPolicyTest ok");
    }
}
