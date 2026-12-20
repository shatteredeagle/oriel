// SPDX-License-Identifier: MIT
package org.oriel;

/**
 * Stream urls from the core carry the access token in the query string. On Android the token goes
 * in an Authorization header instead, so it is in no url, log line or playlist item. Pure Java.
 */
public final class UrlAuth {
    private UrlAuth() {}

    /** Returns {urlWithoutToken, token or null}. Only the query parameter named "token" is moved. */
    public static String[] split(String url) {
        if (url == null) return new String[] {"", null};
        int q = url.indexOf('?');
        if (q < 0) return new String[] {url, null};
        int frag = url.indexOf('#', q);
        String base = url.substring(0, q);
        String query = frag < 0 ? url.substring(q + 1) : url.substring(q + 1, frag);
        String tail = frag < 0 ? "" : url.substring(frag);
        String token = null;
        StringBuilder kept = new StringBuilder();
        for (String part : query.split("&")) {
            if (part.isEmpty()) continue;
            int eq = part.indexOf('=');
            String key = eq < 0 ? part : part.substring(0, eq);
            if (key.equals("token")) {
                token = eq < 0 ? "" : percentDecode(part.substring(eq + 1));
            } else {
                if (kept.length() > 0) kept.append('&');
                kept.append(part);
            }
        }
        String out = kept.length() == 0 ? base + tail : base + "?" + kept + tail;
        return new String[] {out, token == null || token.isEmpty() ? null : token};
    }

    /**
     * The request properties for a stream: the bearer token (when the url carried one) and, behind Cloudflare Access, the
     * service token headers. Blank id or secret means no gateway headers. Never logged.
     */
    public static java.util.Map<String, String> requestProperties(String token, String accessId, String accessSecret) {
        return requestProperties(token, accessId, accessSecret, null);
    }

    /** Same, plus the Oriel gateway session as X-Oriel-Session (a header: ExoPlayer can send one, so no ?oriel_session= in any url). */
    public static java.util.Map<String, String> requestProperties(String token, String accessId, String accessSecret, String gatewaySession) {
        java.util.Map<String, String> m = new java.util.LinkedHashMap<>();
        if (gatewaySession != null && !gatewaySession.isEmpty()) m.put("X-Oriel-Session", gatewaySession);
        if (token != null && !token.isEmpty()) m.put("Authorization", "Bearer " + token);
        if (accessId != null && !accessId.isEmpty() && accessSecret != null && !accessSecret.isEmpty()) {
            m.put("CF-Access-Client-Id", accessId);
            m.put("CF-Access-Client-Secret", accessSecret);
        }
        return m;
    }

    private static String percentDecode(String s) {
        try {
            return java.net.URLDecoder.decode(s.replace("+", "%2B"), "UTF-8");
        } catch (Exception e) {
            return s;
        }
    }
}
