// SPDX-License-Identifier: MIT
package org.oriel.auto;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;

/**
 * Whether the user is signed in, read from the core's own settings file (core-session.ini, key server/username, which
 * Session::logout removes) so the service can tell "signed out" from "library not loaded yet" before Qt runs. The
 * snapshot is deliberately not erased on sign-out (an empty library never replaces it), so this check is also what
 * keeps a signed-out car from showing the previous user's books.
 */
public final class SessionProbe {
    private SessionProbe() {}

    public static boolean isSignedIn(File iniFile) {
        if (iniFile == null || !iniFile.isFile()) return false;
        try (BufferedReader r = new BufferedReader(new InputStreamReader(new FileInputStream(iniFile), StandardCharsets.UTF_8))) {
            boolean inServer = false;
            String line;
            while ((line = r.readLine()) != null) {
                line = line.trim();
                if (line.startsWith("[")) { inServer = line.equalsIgnoreCase("[server]"); continue; }
                if (inServer && line.startsWith("username=") && line.length() > "username=".length()) return true;
                if (line.startsWith("server\\username=") && line.length() > "server\\username=".length()) return true;
            }
        } catch (IOException e) {
            return false;
        }
        return false;
    }
}
