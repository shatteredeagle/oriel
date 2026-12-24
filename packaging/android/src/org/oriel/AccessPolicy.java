// SPDX-License-Identifier: MIT
package org.oriel;

import java.util.Arrays;
import java.util.Collections;
import java.util.HashSet;
import java.util.Set;

/**
 * Who may browse the library and use the custom (speed, sleep, bookmark) commands of the media session. Pure Java so it is
 * tested without a device. Package names are matched exactly (a sideloaded app can carry any prefix, such as `android.auto.x`);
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
    /** Debug builds also accept the Media Controller Test app and org.oriel.* test harnesses. */
    static final String MEDIA_CONTROLLER_TEST = "com.android.mediacontrollertest";

    /** True when the controller gets library access and the custom commands; false: transport commands only. */
    static boolean trusted(String pkg, String appId, boolean systemUid, boolean autoCompanion, boolean platformTrusted, boolean debuggable) {
        if (pkg == null) return false;
        return pkg.equals(appId) || ALLOWED_PACKAGES.contains(pkg) || systemUid || autoCompanion || platformTrusted
            || (debuggable && (pkg.equals(MEDIA_CONTROLLER_TEST) || pkg.startsWith("org.oriel.")));
    }
}
