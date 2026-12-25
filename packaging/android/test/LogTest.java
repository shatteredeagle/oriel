// SPDX-License-Identifier: MIT
// Desktop test of OrielLog (file log, redaction, rotation) and StallDetector. Run: packaging/android/test/run.sh
package org.oriel;

import java.io.File;
import java.nio.file.Files;

public class LogTest {
    static int failures;

    static void check(boolean ok, String what) {
        if (!ok) { failures++; System.err.println("FAIL: " + what); }
    }

    public static void main(String[] a) throws Exception {
        // redaction
        String r = OrielLog.redact("GET https://user:pw@books.example.com:13378/api/items/abc/file?token=SECRET123&x=1 Authorization: Bearer abc.def.ghi");
        check(!r.contains("SECRET123") && !r.contains("pw@") && !r.contains("abc.def.ghi") && !r.contains("/api/items"), "redact: " + r);
        check(r.contains("books.example.com"), "host kept: " + r);
        check(!OrielLog.redact("password=hunter2 ok").contains("hunter2"), "password");
        check(!OrielLog.redact("CF-Access-Client-Secret: abcdef0123 and cf-access-client-id=xyz.access").matches(".*(abcdef0123|xyz\\.access).*"), "Cloudflare Access headers");
        String[] secrets = {
            "{\"token\":\"s3cr3tA\",\"x\":1}", "{\"accessToken\": \"s3cr3tA\"}", "{\"refreshToken\":\"s3cr3tA\"}",
            "refresh_token=s3cr3tA&a=b", "Authorization: Basic s3cr3tA", "authorization=\"Bearer s3cr3tA\"", "{'idToken': 's3cr3tA'}",
            "x-api-key: s3cr3tA", "Cookie: sid=1; accessToken=s3cr3tA", "client_secret=s3cr3tA", "{\"password\":\"s3cr3tA with space\"}",
        };
        for (String x : secrets) {
            String o = OrielLog.redact(x);
            check(!o.contains("s3cr3tA") && !o.contains("with space"), "redacted JSON/header form: " + x + " -> " + o);
        }
        check(OrielLog.redact("{\"token\":\"s3cr3tA\",\"x\":1}").contains("\"x\":1"), "other JSON fields kept");
        check(OrielLog.redact("position 12345 fine").equals("position 12345 fine"), "plain text untouched");
        check(OrielLog.redact(null).equals("null"), "null");

        // format
        String l = OrielLog.format(0L, 'I', "T", 42, "core", "main", "hello");
        check(l.matches("\\d\\d:\\d\\d:\\d\\d\\.\\d\\d\\d I/T \\[42:core main\\] hello\\n"), "format: " + l);

        // writing, line integrity, prune
        File dir = Files.createTempDirectory("orielog").toFile();
        File old = new File(dir, "oriel-20200101.log");
        check(old.createNewFile(), "old file");
        File keep = new File(dir, "oriel-" + new java.text.SimpleDateFormat("yyyyMMdd").format(new java.util.Date()) + ".log");
        OrielLog.init(dir, "core", 7);
        check(!old.exists(), "old day file pruned");
        OrielLog.i("Test", "first line token=abc");
        OrielLog.w("Test", "second\nthird");
        String body = new String(Files.readAllBytes(keep.toPath()), "UTF-8");
        check(body.contains("first line token=<redacted>"), "line written and redacted: " + body);
        check(body.contains("W/Test"), "warning level");
        check(OrielLog.files().length == 1, "files()");

        // 2 MB cap: one marker, then silence
        String chunk = new String(new char[1000]).replace('\0', 'x');
        for (int i = 0; i < 2500; i++) OrielLog.i("Fill", chunk);
        long size = keep.length();
        check(size <= OrielLog.MAX_FILE_BYTES + 100, "capped: " + size);
        String tail = new String(Files.readAllBytes(keep.toPath()), "UTF-8");
        check(tail.indexOf("further lines dropped") == tail.lastIndexOf("further lines dropped") && tail.contains("further lines dropped"), "one cap marker");

        // stall rule
        StallDetector s = new StallDetector(3);
        check(!s.beat(true, true, 1000), "moving 1");
        check(!s.beat(true, true, 1000), "still 1");
        check(!s.beat(true, true, 1000), "still 2");
        check(s.beat(true, true, 1000), "still 3 = stall");
        check(!s.beat(true, true, 2000), "moved again");
        check(!s.beat(false, false, 2000), "paused is not a stall");
        s.beat(true, false, 3000);
        s.beat(true, false, 3000);
        s.beat(true, false, 3000);
        check(!s.beat(true, false, 3000), "buffering (not isPlaying) is not a stall");

        if (failures == 0) System.out.println("LogTest OK");
        else { System.out.println(failures + " failures"); System.exit(1); }
    }
}
