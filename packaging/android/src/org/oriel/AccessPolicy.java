// SPDX-License-Identifier: MIT
package org.oriel;

import java.security.MessageDigest;
import java.util.Arrays;
import java.util.Collection;
import java.util.Collections;
import java.util.HashSet;
import java.util.Set;

/**
 * Who may browse the library and use the custom (speed, sleep, bookmark) commands of the media session. Pure Java so it is
 * tested without a device. Package names are matched exactly (a sideloaded app can carry any prefix, such as `android.auto.x`), and a listed name also has to be
 * verified (system app or known signing certificate, R3S-15) because a name alone can be taken by a sideloaded app;
 * a controller the platform vouches for (isTrusted: system signature, MEDIA_CONTENT_CONTROL, notification listener), the
 * Android Auto companion and the system uid are accepted as before.
 */
final class AccessPolicy {
    private AccessPolicy() {}

    static final Set<String> ALLOWED_PACKAGES = Collections.unmodifiableSet(new HashSet<>(Arrays.asList(
        "com.google.android.projection.gearhead",       // Android Auto
        "com.google.android.googlequicksearchbox",      // Google Assistant, voice "play X"
        "com.google.android.carassistant",              // Assistant / Gemini surface used on the car screen
        "com.google.android.apps.automotive.templates.host", // Automotive OS host (not a goal, harmless)
        "com.android.systemui",                          // lock screen, quick settings, media output
        "com.android.bluetooth",                         // AVRCP browsing from car stereos
        "android"                                        // the framework: media buttons
    )));
    /**
     * SHA-256 of the signing certificates of Google's Android Auto and Assistant packages: the release=true entries of the UAMP
     * sample's allowed_media_browser_callers.xml (a sample's list, not a platform guarantee; its release=false developer keys are left out). A package on ALLOWED_PACKAGES counts only when it is a system app or is signed with one of
     * these: a sideloaded app that picks a free package name has neither. Lowercase hex, no colons.
     */
    static final Set<String> KNOWN_CERT_SHA256 = Collections.unmodifiableSet(new HashSet<>(Arrays.asList(
        "fdb00c43dbde8b51cb312aa81d3b5fa17713adb94b28f598d77f8eb89daceedf",   // Android Auto, prod release key
        "1ca8dcc0bed3cbd872d2cb791200c0292ca9975768a82d676b8b424fb65b5295",   // Android Auto, rotated prod release key
        "f0fd6c5b410f25cb25c3b53346c8972fae30f8ee7411df910480ad6b2d60db83",   // Google app, release key
        "74b6fbf710e8d90d44d340125889b42306a62c4379d0e5a66220e3a68abf90e2"   // Google Assistant on Android Automotive OS, release key
    )));

    /** True when the package really is the app its name says: preinstalled (system flag) or signed by a known certificate. */
    static boolean packageVerified(boolean systemApp, Collection<String> certSha256Hex) { return packageVerified(systemApp, null, certSha256Hex); }

    /** Google Play only installs a package under a name its publisher owns, and only Play (or adb) can record it as the installer: a sideloaded look-alike cannot. */
    static final String PLAY_STORE = "com.android.vending";

    static boolean packageVerified(boolean systemApp, String installer, Collection<String> certSha256Hex) {
        if (systemApp || PLAY_STORE.equals(installer)) return true;
        if (certSha256Hex != null)
            for (String d : certSha256Hex) if (d != null && KNOWN_CERT_SHA256.contains(d.toLowerCase(java.util.Locale.ROOT))) return true;
        return false;
    }

    static String sha256Hex(byte[] cert) {
        try {
            byte[] d = MessageDigest.getInstance("SHA-256").digest(cert);
            StringBuilder b = new StringBuilder();
            for (byte x : d) b.append(String.format(java.util.Locale.ROOT, "%02x", x & 0xff));
            return b.toString();
        } catch (java.security.NoSuchAlgorithmException e) {
            throw new IllegalStateException(e);
        }
    }

    /** Debug builds also accept the Media Controller Test app and org.oriel.* test harnesses. */
    static final String MEDIA_CONTROLLER_TEST = "com.android.mediacontrollertest";

    /** True when the controller gets library access and the custom commands; false: transport commands only. */
    static boolean trusted(String pkg, String appId, boolean systemUid, boolean autoCompanion, boolean platformTrusted, boolean debuggable,
                           boolean allowedPackageVerified) {
        if (pkg == null) return false;
        return pkg.equals(appId) || (ALLOWED_PACKAGES.contains(pkg) && allowedPackageVerified) || systemUid || autoCompanion || platformTrusted
            || (debuggable && (pkg.equals(MEDIA_CONTROLLER_TEST) || pkg.startsWith("org.oriel.")));
    }
}
