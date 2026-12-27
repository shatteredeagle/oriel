// SPDX-License-Identifier: MIT
package org.oriel;

import java.io.File;
import java.io.IOException;

/** The pure decisions of the in-app update (docs/updates.md), kept free of android.* so a plain JDK can test them. */
final class UpdateLogic {
    private UpdateLogic() {}

    /** Google Play installs get their updates from Play: the in-app update is switched off for them. */
    static boolean isPlayInstaller(String installerPackage) {
        return AccessPolicy.PLAY_STORE.equals(installerPackage);
    }

    /** True only for a regular .apk file that lives inside `dir` (after resolving links and ".."): the one folder the update is downloaded to. */
    static boolean isApkInside(File file, File dir) {
        try {
            if (file == null || dir == null || !file.isFile()) return false;
            if (!file.getName().toLowerCase(java.util.Locale.ROOT).endsWith(".apk")) return false;
            String f = file.getCanonicalPath(), d = dir.getCanonicalPath();
            return f.startsWith(d.endsWith(File.separator) ? d : d + File.separator);
        } catch (IOException e) {
            return false;
        }
    }
}
