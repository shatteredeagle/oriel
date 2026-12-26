// SPDX-License-Identifier: MIT
package org.oriel;

import java.util.Collections;
import java.util.LinkedHashMap;
import java.util.Map;

/**
 * The request properties (Authorization, X-Oriel-Session, the Access token) of the player's http sources, shared by the factory and every
 * source it made. ExoPlayer makes one source per media period and re-opens it for every seek, so a source must read the current
 * properties when it OPENS, not copy them when it is made: a token refreshed mid-book has to reach the next range request of the
 * same file (found in the emulator: after a refresh the seek still sent the old token and got a 401). Pure Java.
 */
final class RequestProps {
    private volatile Map<String, String> props = Collections.emptyMap();

    void set(Map<String, String> p) { props = p == null ? Collections.<String, String>emptyMap() : new LinkedHashMap<>(p); }

    Map<String, String> get() { return props; }
}
