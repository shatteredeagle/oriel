// SPDX-License-Identifier: MIT
package org.oriel;

import android.util.Log;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.text.SimpleDateFormat;
import java.util.Arrays;
import java.util.Date;
import java.util.Locale;
import java.util.regex.Pattern;

/**
 * Always-on persistent log. Android's logcat rolls over in minutes; a playback problem in a car is found hours later.
 * One file per day under filesDir/logs (oriel-YYYYMMDD.log), both processes (UI and :core) append to the same file, one
 * line per write (O_APPEND, so lines do not interleave). A day file is capped at {@link #MAX_FILE_BYTES}; past it the
 * line is dropped and a single marker is written. Files older than {@link #KEEP_DAYS} days are deleted when the log opens.
 *
 * Line format: "HH:mm:ss.SSS I/Tag [pid:process thread] message". Nothing here may throw: logging must never break playback.
 * Tokens, passwords and credentials in urls are removed by {@link #redact}; callers should still not pass them in.
 * The Android-free core (init with a directory, write, redact, prune) is covered by packaging/android/test.
 */
public final class OrielLog {
    public static final long MAX_FILE_BYTES = 2L * 1024 * 1024;
    public static final int KEEP_DAYS = 7;
    private static final String PREFIX = "oriel-", SUFFIX = ".log";

    private static final Object LOCK = new Object();
    private static File dir;
    private static String proc = "?";
    private static int pid;
    private static String openDay = "";
    private static FileOutputStream out;
    private static boolean capped;
    private static long size;

    private OrielLog() {}

    /** Idempotent. processName is a short tag such as "ui" or "core". */
    public static void init(File logsDir, String processName, int processId) {
        synchronized (LOCK) {
            if (dir != null) return;
            dir = logsDir; proc = processName; pid = processId;
            try { if (!dir.isDirectory() && !dir.mkdirs() && !dir.isDirectory()) dir = null; } catch (RuntimeException e) { dir = null; }
            if (dir != null) prune(dir, System.currentTimeMillis());
        }
    }

    /** Android entry: logs go to filesDir/logs; the process tag is "core" for ":core", "ui" for the main process. */
    public static void init(android.content.Context ctx) {
        synchronized (LOCK) {
            if (dir != null) return;
        }
        String name = "ui";
        try {
            String p = android.app.Application.getProcessName();
            if (p != null && p.endsWith(":core")) name = "core";
        } catch (RuntimeException e) { /* keep ui */ }
        init(new File(ctx.getApplicationContext().getFilesDir(), "logs"), name, android.os.Process.myPid());
    }

    public static File dir() { synchronized (LOCK) { return dir; } }

    public static void i(String tag, String msg) { write('I', tag, msg); }
    public static void w(String tag, String msg) { write('W', tag, msg); }
    public static void e(String tag, String msg) { write('E', tag, msg); }
    public static void e(String tag, String msg, Throwable t) { write('E', tag, msg + "\n" + stack(t)); }

    /** From C++ (qInstallMessageHandler): level 0 debug, 1 info, 2 warning, 3 critical, 4 fatal. */
    public static void fromNative(int level, String msg) {
        write(level >= 3 ? 'E' : level == 2 ? 'W' : level == 1 ? 'I' : 'D', "qt", msg);
    }

    public static String stack(Throwable t) {
        java.io.StringWriter sw = new java.io.StringWriter();
        t.printStackTrace(new java.io.PrintWriter(sw));
        return sw.toString();
    }

    static void write(char level, String tag, String msg) {
        try {
            String line = format(System.currentTimeMillis(), level, tag, pid, proc, Thread.currentThread().getName(), redact(msg));
            append(line);
            if (level != 'D') Log.println(level == 'E' ? Log.ERROR : level == 'W' ? Log.WARN : Log.INFO, "Oriel", "[" + tag + "] " + redact(msg));   // logcat too
        } catch (Throwable ignored) { /* never break the caller (and a plain JDK test has only android.jar stubs) */ }
    }

    static String format(long now, char level, String tag, int pid, String proc, String thread, String msg) {
        return new SimpleDateFormat("HH:mm:ss.SSS", Locale.US).format(new Date(now)) + " " + level + "/" + tag + " [" + pid + ":" + proc + " " + thread + "] "
            + msg.replace("\r", "") + "\n";
    }

    private static void append(String line) {
        synchronized (LOCK) {
            if (dir == null) return;
            long now = System.currentTimeMillis();
            String day = new SimpleDateFormat("yyyyMMdd", Locale.US).format(new Date(now));
            try {
                if (out == null || !day.equals(openDay)) {
                    if (out != null) try { out.close(); } catch (IOException ignored) { }
                    File f = new File(dir, PREFIX + day + SUFFIX);
                    out = new FileOutputStream(f, true);
                    openDay = day; size = f.length(); capped = false;
                    if (size == 0) prune(dir, now);
                }
                byte[] b = line.getBytes(StandardCharsets.UTF_8);
                if (size + b.length > MAX_FILE_BYTES) {
                    if (!capped) { capped = true; byte[] m = "-- day file reached 2 MB, further lines dropped --\n".getBytes(StandardCharsets.UTF_8); out.write(m); }
                    return;
                }
                out.write(b);   // unbuffered FileOutputStream: the line is in the file when this returns
                size += b.length;
            } catch (IOException e) {
                out = null;   // reopen next time
            }
        }
    }

    /** Deletes day files older than KEEP_DAYS (by the date in the name). */
    static void prune(File d, long now) {
        File[] fs = d.listFiles();
        if (fs == null) return;
        String oldest = new SimpleDateFormat("yyyyMMdd", Locale.US).format(new Date(now - (KEEP_DAYS - 1) * 86_400_000L));
        for (File f : fs) {
            String n = f.getName();
            if (n.startsWith(PREFIX) && n.endsWith(SUFFIX) && n.length() == PREFIX.length() + 8 + SUFFIX.length()
                && n.substring(PREFIX.length(), PREFIX.length() + 8).compareTo(oldest) < 0) f.delete();
        }
    }

    /** All day files, oldest first. */
    public static File[] files() {
        File d = dir();
        File[] fs = d == null ? null : d.listFiles((x, n) -> n.startsWith(PREFIX) && n.endsWith(SUFFIX));
        if (fs == null) return new File[0];
        Arrays.sort(fs);
        return fs;
    }

    // ---- redaction ----------------------------------------------------------------------------------------

    private static final Pattern BEARER = Pattern.compile("(?i)(bearer\\s+)[A-Za-z0-9._~+/=-]+");
    /**
     * Any key that names a credential, in query, header, key=value or JSON form: token, accessToken, refresh_token, id-token,
     * api_key, password, secret, authorization, cookie, credential (also inside a longer key), then = or :, then a quoted or
     * bare value. The quotes around the key and the value are optional.
     */
    private static final Pattern PARAM = Pattern.compile(
        "(?i)((?:token|secret|passw(?:or)?d|pwd|api[_-]?key|authorization|cookie|credential)[\\w.-]*[\"']?\\s*[:=]\\s*)(\"[^\"]*\"|'[^']*'|[^&\\s\"',;}\\]]+)");
    private static final Pattern BASIC = Pattern.compile("(?i)\\b((?:basic|digest)\\s+)[A-Za-z0-9._~+/=-]+");
    private static final Pattern CF_ACCESS = Pattern.compile("(?i)(cf-access-client-(?:id|secret)\\s*[:=]\\s*)[^\\s,;&\"']+");
    private static final Pattern USERINFO = Pattern.compile("(?i)(https?://)[^/\\s:@]+(?::[^/\\s@]*)?@");
    private static final Pattern URL_PATH_TOKEN = Pattern.compile("(?i)(https?://[^/\\s]+)/[^\\s]*");

    /** Removes bearer tokens, token/password parameters, user:pass@ in urls, and reduces every url to scheme://host. */
    public static String redact(String s) {
        if (s == null) return "null";
        s = BEARER.matcher(s).replaceAll("$1<redacted>");
        s = CF_ACCESS.matcher(s).replaceAll("$1<redacted>");
        s = USERINFO.matcher(s).replaceAll("$1<cred>@");
        s = BASIC.matcher(s).replaceAll("$1<redacted>");
        s = PARAM.matcher(s).replaceAll("$1<redacted>");
        s = URL_PATH_TOKEN.matcher(s).replaceAll("$1/<path>");
        return s;
    }
}
