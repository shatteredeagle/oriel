// SPDX-License-Identifier: MIT
// Source lint for calls newer than minSdk 28 (R2-6): each must sit under a Build.VERSION.SDK_INT guard within a few lines
// above it. No device or emulator is needed; this does not replace running on API 28. Run: packaging/android/test/run.sh <out> (cwd-independent)
package org.oriel;

import java.io.File;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.List;
import java.util.regex.Pattern;

public class ApiLevelLintTest {
    static int fails = 0;

    /** pattern of the call, and the minimum SDK_INT the guard must mention. */
    static final Object[][] RULES = {
        {Pattern.compile("getParcelableExtra\\([^;]*,\\s*[\\w.]+\\.class\\)"), 33},
        {Pattern.compile("setForegroundServiceBehavior\\("), 31},
        {Pattern.compile("startForeground\\([^;,]+,[^;,]+,[^;]+\\)"), 29},
    };

    /** Library calls that exist only on newer releases and have no desugaring: never allowed (use org.oriel.core.Streams etc.). */
    static final Object[][] BANNED = {
        {Pattern.compile("\\.readAllBytes\\(\\)"), "InputStream.readAllBytes is API 33: use org.oriel.core.Streams.readAll"},
        {Pattern.compile("\\.readNBytes\\("), "InputStream.readNBytes is API 33"},
        {Pattern.compile("\\.transferTo\\("), "InputStream.transferTo is API 33"},
        {Pattern.compile("Files\\.(readString|writeString)\\("), "Files.readString/writeString is API 33"},
        {Pattern.compile("\\bPath\\.of\\("), "Path.of is API 33: use Paths.get"},
        {Pattern.compile("\\b(List|Set|Map)\\.(of|copyOf|entry)\\("), "List.of/Set.of/Map.of is API 30"},
        {Pattern.compile("\\.(isBlank|strip|stripLeading|stripTrailing)\\(\\)"), "String.isBlank/strip is not in the Android library below API 33"},
    };

    public static void main(String[] a) throws Exception {
        File root = new File(a[0]);
        List<File> files = new ArrayList<>();
        collect(root, files);
        int seen = 0;
        for (File f : files) {
            List<String> lines = Files.readAllLines(f.toPath());
            for (int i = 0; i < lines.size(); i++) {
                String code = lines.get(i).replaceAll("//.*", "");
                if (!f.getName().equals("Streams.java"))
                    for (Object[] b : BANNED)
                        if (((Pattern) b[0]).matcher(code).find()) { fails++; System.out.println("FAIL: " + b[1] + " at " + f.getName() + ":" + (i + 1) + ": " + lines.get(i).trim()); }
                for (Object[] r : RULES) {
                    if (!((Pattern) r[0]).matcher(lines.get(i)).find()) continue;
                    seen++;
                    int need = (Integer) r[1];
                    boolean guarded = false;
                    for (int j = Math.max(0, i - 6); j <= i; j++)
                        if (lines.get(j).matches(".*SDK_INT\\s*>=\\s*(\\d+).*") && sdk(lines.get(j)) >= need) guarded = true;
                    if (!guarded) { fails++; System.out.println("FAIL: unguarded API " + need + " call " + f.getName() + ":" + (i + 1) + ": " + lines.get(i).trim()); }
                }
            }
        }
        if (seen == 0) { fails++; System.out.println("FAIL: lint found no call sites (patterns out of date?)"); }
        if (fails > 0) { System.out.println(fails + " failure(s)"); System.exit(1); }
        System.out.println("ApiLevelLintTest ok (" + seen + " guarded call sites)");
    }

    static int sdk(String line) {
        java.util.regex.Matcher m = Pattern.compile("SDK_INT\\s*>=\\s*(\\d+)").matcher(line);
        return m.find() ? Integer.parseInt(m.group(1)) : 0;
    }

    static void collect(File d, List<File> out) {
        File[] fs = d.listFiles();
        if (fs == null) return;
        for (File f : fs) { if (f.isDirectory()) collect(f, out); else if (f.getName().endsWith(".java")) out.add(f); }
    }
}
