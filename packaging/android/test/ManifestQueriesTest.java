// SPDX-License-Identifier: MIT
package org.oriel;

import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Paths;
import java.util.HashSet;
import java.util.Set;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * On Android 11+ PackageVerifier can only look up a package the manifest declares in <queries> (R3S-15): the emulator showed every
 * allow-listed Google package refused, because the lookup threw NameNotFoundException. Every AccessPolicy.ALLOWED_PACKAGES entry
 * (but "android", which is always visible) must therefore be a <queries><package> in AndroidManifest.xml.
 * Usage: ManifestQueriesTest <path to AndroidManifest.xml>
 */
public class ManifestQueriesTest {
    public static void main(String[] a) throws Exception {
        String xml = new String(Files.readAllBytes(Paths.get(a[0])), StandardCharsets.UTF_8);
        Matcher q = Pattern.compile("(?s)<queries>(.*?)</queries>").matcher(xml);
        Set<String> declared = new HashSet<>();
        while (q.find()) {
            Matcher p = Pattern.compile("<package\\s+android:name=\"([^\"]+)\"").matcher(q.group(1).replaceAll("(?s)<!--.*?-->", ""));
            while (p.find()) declared.add(p.group(1));
        }
        int fails = 0;
        for (String pkg : AccessPolicy.ALLOWED_PACKAGES) {
            if (pkg.equals("android")) continue;
            if (!declared.contains(pkg)) { fails++; System.out.println("FAIL: <queries> has no <package> for " + pkg); }
        }
        if (fails > 0) System.exit(1);
        System.out.println("ManifestQueriesTest ok (" + declared.size() + " packages declared)");
    }
}
