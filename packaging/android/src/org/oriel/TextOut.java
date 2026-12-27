// SPDX-License-Identifier: MIT
package org.oriel;

import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.view.View;

/** Two small outputs of the sign-in screens: offer a short text to the share sheet, and say a state change aloud for TalkBack. */
public final class TextOut {
    private TextOut() {}

    /** The system share sheet with `text` (the pairing code for the server's owner). False when the sheet could not be started. */
    public static boolean shareText(Context ctx, String text, String title) {
        try {
            Intent send = new Intent(Intent.ACTION_SEND).setType("text/plain").putExtra(Intent.EXTRA_TEXT, text);
            Intent chooser = Intent.createChooser(send, title).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
            ctx.startActivity(chooser);
            return true;
        } catch (RuntimeException e) {
            OrielLog.e("OrielShare", "share text failed: " + e, e);
            return false;
        }
    }

    /** TalkBack (and other services) read `text` out without moving the focus. Must run on the UI thread; a no-op when no service listens. */
    @SuppressWarnings("deprecation")   // announceForAccessibility is deprecated from API 36 but still the one call every TalkBack version reads
    public static void announce(Context ctx, String text) {
        try {
            if (!(ctx instanceof Activity)) return;
            View v = ((Activity) ctx).getWindow().getDecorView();
            v.announceForAccessibility(text);
        } catch (RuntimeException e) {
            OrielLog.e("OrielAnnounce", "announce failed: " + e, e);
        }
    }
}
