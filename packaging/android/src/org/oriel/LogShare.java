// SPDX-License-Identifier: MIT
package org.oriel;

import android.content.Context;
import android.content.Intent;
import android.net.Uri;
import androidx.core.content.FileProvider;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;

/** Settings, About, "Share log": the day files of OrielLog joined into one text file and offered to the share sheet. */
public final class LogShare {
    private LogShare() {}

    /** Called from the UI (JNI). Returns false when there is no log or the sheet could not be started. */
    public static boolean share(Context ctx) {
        try {
            OrielLog.init(ctx);
            File out = bundle(ctx);
            if (out == null) return false;
            Uri uri = FileProvider.getUriForFile(ctx, ctx.getPackageName() + ".qtprovider", out);
            Intent send = new Intent(Intent.ACTION_SEND).setType("text/plain").putExtra(Intent.EXTRA_STREAM, uri)
                .putExtra(Intent.EXTRA_SUBJECT, "Oriel log").addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
            Intent chooser = Intent.createChooser(send, "Share Oriel log").addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_GRANT_READ_URI_PERMISSION);
            ctx.startActivity(chooser);
            return true;
        } catch (RuntimeException | IOException e) {
            OrielLog.e("OrielShare", "share failed: " + e, e);
            return false;
        }
    }

    /** filesDir/logs/share/oriel-log.txt: a header line, then every day file, oldest first. */
    static File bundle(Context ctx) throws IOException {
        File[] days = OrielLog.files();
        if (days.length == 0) return null;
        File dir = new File(OrielLog.dir(), "share");
        if (!dir.isDirectory() && !dir.mkdirs()) throw new IOException("cannot create " + dir);
        File out = new File(dir, "oriel-log.txt");
        String ver = "?";
        try { ver = ctx.getPackageManager().getPackageInfo(ctx.getPackageName(), 0).versionName; } catch (Exception ignored) { }
        try (FileOutputStream o = new FileOutputStream(out, false)) {
            o.write(("# Oriel log, app " + ver + ", " + android.os.Build.MODEL + ", Android " + android.os.Build.VERSION.RELEASE + " (API " + android.os.Build.VERSION.SDK_INT + ")\n")
                .getBytes("UTF-8"));
            byte[] buf = new byte[16384];
            for (File f : days) {
                o.write(("# ---- " + f.getName() + "\n").getBytes("UTF-8"));
                try (FileInputStream in = new FileInputStream(f)) {
                    int n;
                    while ((n = in.read(buf)) > 0) o.write(buf, 0, n);
                }
            }
        }
        return out;
    }
}
