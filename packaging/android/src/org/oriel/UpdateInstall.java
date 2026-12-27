// SPDX-License-Identifier: MIT
package org.oriel;

import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.Build;
import android.provider.Settings;
import androidx.core.content.FileProvider;
import java.io.File;

/**
 * The Android half of Settings, Updates (docs/updates.md). Called from the Qt UI process (JNI, src/app/android/update_android.cpp):
 * the download and the SHA-256 check happened in C++; this only hands the verified APK to the system package installer, which
 * refuses an APK signed with a different key than the installed app. Never installs silently: the user confirms in the system dialog.
 */
public final class UpdateInstall {
    private static final String TAG = "OrielUpdate";
    public static final int STARTED = 0, NEEDS_PERMISSION = 1, FAILED = 2;

    private UpdateInstall() {}

    /** True when Google Play installed this copy (then Play updates it and the in-app update stays off). */
    public static boolean isPlayInstall(Context ctx) {
        try {
            PackageManager pm = ctx.getPackageManager();
            String installer = Build.VERSION.SDK_INT >= 30 ? pm.getInstallSourceInfo(ctx.getPackageName()).getInstallingPackageName()
                                                           : pm.getInstallerPackageName(ctx.getPackageName());
            return UpdateLogic.isPlayInstaller(installer);
        } catch (Exception e) {
            return false;
        }
    }

    /** Opens the system installer for `path` (an .apk under filesDir/updates). STARTED, NEEDS_PERMISSION (the "install unknown apps" page of this app was opened) or FAILED. */
    public static int install(Context ctx, String path) {
        try {
            File apk = new File(path);
            if (!UpdateLogic.isApkInside(apk, new File(ctx.getFilesDir(), "updates"))) {
                OrielLog.w(TAG, "refused: not an apk inside the updates folder");
                return FAILED;
            }
            if (Build.VERSION.SDK_INT >= 26 && !ctx.getPackageManager().canRequestPackageInstalls()) {
                Intent s = new Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES, Uri.parse("package:" + ctx.getPackageName()))
                    .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
                ctx.startActivity(s);
                return NEEDS_PERMISSION;
            }
            Uri uri = FileProvider.getUriForFile(ctx, ctx.getPackageName() + ".qtprovider", apk);
            Intent i = new Intent(Intent.ACTION_VIEW).setDataAndType(uri, "application/vnd.android.package-archive")
                .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_ACTIVITY_NEW_TASK);
            ctx.startActivity(i);
            return STARTED;
        } catch (RuntimeException e) {
            OrielLog.e(TAG, "install failed: " + e, e);
            return FAILED;
        }
    }
}
