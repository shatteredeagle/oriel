// SPDX-License-Identifier: MIT
package org.oriel;

import java.util.Locale;

/** The cycling rules of the car buttons (design 16.5). Pure Java, unit tested on a desktop (packaging/android/test). */
public final class ActionLogic {
    public static final double[] RATES = {1.0, 1.25, 1.5, 1.75, 2.0};
    public static final int[] SLEEP_MINUTES = {15, 30, 60};

    private ActionLogic() {}

    public static double nextRate(double current) {
        for (double r : RATES) if (r > current + 0.01) return r;
        return RATES[0];
    }

    /** The argument for CMD_SLEEP after the current state: 15, 30, 60 minutes, then end of chapter (-1), then off (0). */
    public static int nextSleep(int mode, int remainingSec, int selectedMin) {
        if (mode == 0) return SLEEP_MINUTES[0];
        if (mode == 2) return 0;
        int cur = selectedMin > 0 ? selectedMin : (remainingSec + 59) / 60;
        for (int o : SLEEP_MINUTES) if (o >= cur) return nextAfter(o);
        return -1;
    }

    private static int nextAfter(int minutes) {
        for (int o : SLEEP_MINUTES) if (o > minutes) return o;
        return -1;
    }

    public static String rateText(double r) {
        String s = String.format(Locale.ROOT, "%.2f", r);
        s = s.replaceAll("0+$", "").replaceAll("\\.$", "");
        return s + "x";
    }

}
