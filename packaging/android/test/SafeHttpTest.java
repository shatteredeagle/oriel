// SPDX-License-Identifier: MIT
// R3S-2: redirects on a stream url never carry the credential headers to another origin. Two local servers, a plain JDK.
// Run: packaging/android/test/run.sh
package org.oriel;

import com.sun.net.httpserver.HttpServer;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.InetSocketAddress;
import java.net.URL;
import java.util.ArrayList;
import java.util.Collections;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

public class SafeHttpTest {
    static int fails = 0;
    static void check(boolean ok, String what) { if (!ok) { fails++; System.out.println("FAIL: " + what); } }

    static final List<String> seenB = Collections.synchronizedList(new ArrayList<String>());
    static final List<String> rangeA = Collections.synchronizedList(new ArrayList<String>());

    static URL u(String s) throws Exception { return new URL(s); }

    public static void main(String[] args) throws Exception {
        // origin rule
        check(SafeHttp.sameOrigin(u("https://h/a"), u("https://h/b")), "same origin");
        check(SafeHttp.sameOrigin(u("https://h:443/a"), u("https://H/b")), "default port spelled out, host case");
        check(!SafeHttp.sameOrigin(u("https://h/a"), u("https://other/b")), "other host");
        check(!SafeHttp.sameOrigin(u("https://h/a"), u("http://h/b")), "https to http");
        check(!SafeHttp.sameOrigin(u("https://h/a"), u("https://h:8443/b")), "other port");
        check(!SafeHttp.sameOrigin(u("http://h:8080/a"), u("http://h:9090/b")), "other port, http");
        check(SafeHttp.sameOrigin(u("http://h/a"), u("https://h/b")), "http to https upgrade");
        check(!SafeHttp.sameOrigin(u("http://h:8080/a"), u("https://h/b")), "upgrade that changes the port");
        check(SafeHttp.sameOrigin(u("http://h:8080/a"), u("https://h:8080/b")), "upgrade on the same explicit port");
        check(!SafeHttp.sameOrigin(u("https://h/a"), u("file:///etc/passwd")), "file target");

        HttpServer b = HttpServer.create(new InetSocketAddress("127.0.0.1", 0), 0);
        b.createContext("/", ex -> {
            seenB.add(ex.getRequestURI() + " auth=" + ex.getRequestHeaders().getFirst("Authorization")
                + " sess=" + ex.getRequestHeaders().getFirst("X-Oriel-Session"));
            byte[] body = "other".getBytes();
            ex.sendResponseHeaders(200, body.length);
            ex.getResponseBody().write(body);
            ex.close();
        });
        b.start();
        int pb = b.getAddress().getPort();

        HttpServer a = HttpServer.create(new InetSocketAddress("127.0.0.1", 0), 0);
        a.createContext("/", ex -> {
            String path = ex.getRequestURI().getPath();
            if (path.equals("/cross")) {
                ex.getResponseHeaders().add("Location", "http://localhost:" + pb + "/stolen");   // another host name, same machine
                ex.sendResponseHeaders(302, -1);
            } else if (path.equals("/sameport")) {
                ex.getResponseHeaders().add("Location", "/audio.mp3");
                ex.sendResponseHeaders(302, -1);
            } else if (path.equals("/otherport")) {
                ex.getResponseHeaders().add("Location", "http://127.0.0.1:" + pb + "/stolen");   // same host, other port
                ex.sendResponseHeaders(302, -1);
            } else if (path.equals("/file")) {
                ex.getResponseHeaders().add("Location", "file:///etc/hostname");
                ex.sendResponseHeaders(302, -1);
            } else if (path.equals("/loop")) {
                ex.getResponseHeaders().add("Location", "/loop");
                ex.sendResponseHeaders(302, -1);
            } else {
                rangeA.add(String.valueOf(ex.getRequestHeaders().getFirst("Range")) + " auth=" + ex.getRequestHeaders().getFirst("Authorization"));
                byte[] body = "0123456789".getBytes();
                ex.sendResponseHeaders(200, body.length);
                ex.getResponseBody().write(body);
            }
            ex.close();
        });
        a.start();
        int pa = a.getAddress().getPort();

        Map<String, String> creds = new LinkedHashMap<>();
        creds.put("Authorization", "Bearer SECRET");
        creds.put("X-Oriel-Session", "SESSION");
        creds.put("CF-Access-Client-Secret", "CFSECRET");

        // cross-host redirect: refused, the other server sees nothing
        try {
            SafeHttp.open(u("http://127.0.0.1:" + pa + "/cross"), creds, 0, -1, 2000, 2000);
            check(false, "cross-host redirect should be refused");
        } catch (SafeHttp.RedirectRefused e) { /* expected */ }
        // same host, other port: refused
        try {
            SafeHttp.open(u("http://127.0.0.1:" + pa + "/otherport"), creds, 0, -1, 2000, 2000);
            check(false, "other-port redirect should be refused");
        } catch (SafeHttp.RedirectRefused e) { /* expected */ }
        try {
            SafeHttp.open(u("http://127.0.0.1:" + pa + "/file"), creds, 0, -1, 2000, 2000);
            check(false, "file redirect should be refused");
        } catch (SafeHttp.RedirectRefused e) { /* expected */ }
        check(seenB.isEmpty(), "the other server received no request (saw " + seenB + ")");

        // same-origin redirect: followed, credentials sent on the final hop
        HttpURLConnection c = SafeHttp.open(u("http://127.0.0.1:" + pa + "/sameport"), creds, 3, 4, 2000, 2000);
        check(c.getResponseCode() == 200, "same-origin redirect followed");
        try (InputStream in = c.getInputStream()) { in.read(); }
        c.disconnect();
        check(rangeA.size() == 1 && rangeA.get(0).equals("bytes=3-6 auth=Bearer SECRET"), "range and credentials on the final hop: " + rangeA);

        // a loop ends
        try {
            SafeHttp.open(u("http://127.0.0.1:" + pa + "/loop"), creds, 0, -1, 2000, 2000);
            check(false, "loop should end");
        } catch (java.io.IOException e) { check(!(e instanceof SafeHttp.RedirectRefused), "loop is not an origin refusal"); }

        a.stop(0);
        b.stop(0);
        if (fails > 0) { System.out.println(fails + " failure(s)"); System.exit(1); }
        System.out.println("SafeHttpTest ok");
    }
}
