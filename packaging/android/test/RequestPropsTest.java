// SPDX-License-Identifier: MIT
package org.oriel;

import java.util.HashMap;
import java.util.Map;

public class RequestPropsTest {
    static int fails = 0;
    static void check(String n, boolean ok) { if (!ok) { fails++; System.out.println("FAIL: " + n); } }

    public static void main(String[] a) {
        RequestProps p = new RequestProps();
        check("starts empty", p.get().isEmpty());
        Map<String, String> m = new HashMap<>();
        m.put("Authorization", "Bearer old");
        p.set(m);
        // A source made before a token refresh holds the same object: it must see the new value at its next open (the emulator saw a 401
        // on the seek after a refresh, because the source had copied the old map).
        RequestProps seenBySource = p;
        m.put("Authorization", "Bearer mutated-by-caller");
        check("a caller mutating its map does not change the properties", "Bearer old".equals(seenBySource.get().get("Authorization")));
        Map<String, String> n = new HashMap<>();
        n.put("Authorization", "Bearer new");
        p.set(n);
        check("the refreshed token is what an existing source reads", "Bearer new".equals(seenBySource.get().get("Authorization")));
        p.set(null);
        check("null clears", p.get().isEmpty());
        if (fails > 0) { System.out.println(fails + " failure(s)"); System.exit(1); }
        System.out.println("RequestPropsTest ok");
    }
}
