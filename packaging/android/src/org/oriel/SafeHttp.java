// SPDX-License-Identifier: MIT
package org.oriel;

import java.io.IOException;
import java.net.HttpURLConnection;
import java.net.URL;
import java.util.Locale;
import java.util.Map;

/**
 * Opens an http(s) url with credential headers and follows redirects by hand, staying on the same origin (R3S-2). Media3's own source
 * follows a redirect to any host and sends the default request properties again; with cross-protocol redirects on it also follows
 * https to http, in clear text. Here a hop is followed only when scheme, host and port are those of the url it came from (http to
 * https on the same host is the one upgrade allowed), the rule of src/api/safe_redirect.h. Pure Java: tested with a plain JDK.
 */
final class SafeHttp {
    private SafeHttp() {}

    static final int MAX_HOPS = 8;

    private static int effectivePort(URL u) { return u.getPort() >= 0 ? u.getPort() : u.getDefaultPort(); }

    /** True when a redirect from `from` to `to` keeps the credentials where they belong. */
    static boolean sameOrigin(URL from, URL to) {
        String fs = from.getProtocol().toLowerCase(Locale.ROOT), ts = to.getProtocol().toLowerCase(Locale.ROOT);
        if (!ts.equals("http") && !ts.equals("https")) return false;
        if (!from.getHost().equalsIgnoreCase(to.getHost())) return false;
        if (fs.equals(ts)) return effectivePort(from) == effectivePort(to);
        // http -> https upgrade: an explicit port must be kept, or both use the defaults
        return fs.equals("http") && ts.equals("https") && (to.getPort() < 0 ? from.getPort() < 0 : to.getPort() == from.getPort());
    }

    /** Thrown for a redirect that leaves the origin. */
    static final class RedirectRefused extends IOException {
        RedirectRefused(String m) { super(m); }
    }

    /**
     * Connects and returns the connection with its status line read. `headers` go on every hop, which is why a hop must stay on the
     * origin. A range is sent when position > 0 or length is known (length < 0: unknown). The caller owns the connection.
     */
    static HttpURLConnection open(URL start, Map<String, String> headers, long position, long length, int connectMs, int readMs) throws IOException {
        URL url = start;
        for (int hop = 0; hop <= MAX_HOPS; hop++) {
            String p = url.getProtocol().toLowerCase(Locale.ROOT);
            if (!p.equals("http") && !p.equals("https")) throw new IOException("not an http url");
            HttpURLConnection c = (HttpURLConnection) url.openConnection();
            c.setInstanceFollowRedirects(false);
            c.setConnectTimeout(connectMs);
            c.setReadTimeout(readMs);
            c.setRequestProperty("Accept-Encoding", "identity");
            c.setRequestProperty("User-Agent", "Oriel");
            if (headers != null) for (Map.Entry<String, String> e : headers.entrySet()) c.setRequestProperty(e.getKey(), e.getValue());
            if (position > 0 || length >= 0)
                c.setRequestProperty("Range", "bytes=" + position + "-" + (length >= 0 ? String.valueOf(position + length - 1) : ""));
            int code;
            try {
                code = c.getResponseCode();
            } catch (IOException e) {
                c.disconnect();
                throw e;
            }
            if (code == 301 || code == 302 || code == 303 || code == 307 || code == 308) {
                String loc = c.getHeaderField("Location");
                c.disconnect();
                if (loc == null) throw new IOException("redirect without Location");
                URL next = new URL(url, loc);
                if (!sameOrigin(url, next)) throw new RedirectRefused("redirect to another origin refused");
                url = next;
                continue;
            }
            return c;
        }
        throw new IOException("too many redirects");
    }
}
