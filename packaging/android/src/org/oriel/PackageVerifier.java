// SPDX-License-Identifier: MIT
package org.oriel;

import android.content.Context;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.content.pm.Signature;
import java.util.ArrayList;
import java.util.List;

/** Looks a package up on the device for AccessPolicy: is it a system app, and which certificates sign it (R3S-15). */
final class PackageVerifier {
    private PackageVerifier() {}

    /** True when `pkg` is on the allow-list AND is a system app or signed by a known certificate. Never throws. */
    static boolean isVerifiedAllowed(Context ctx, String pkg) {
        if (pkg == null || !AccessPolicy.ALLOWED_PACKAGES.contains(pkg)) return false;
        try {
            PackageManager pm = ctx.getPackageManager();
            ApplicationInfo ai = pm.getApplicationInfo(pkg, 0);
            boolean system = (ai.flags & (ApplicationInfo.FLAG_SYSTEM | ApplicationInfo.FLAG_UPDATED_SYSTEM_APP)) != 0;
            if (system) return true;
            String installer = null;
            try {
                installer = android.os.Build.VERSION.SDK_INT >= 30 ? pm.getInstallSourceInfo(pkg).getInstallingPackageName() : pm.getInstallerPackageName(pkg);
            } catch (Exception e) { /* unknown installer: the certificate decides */ }
            PackageInfo pi = pm.getPackageInfo(pkg, PackageManager.GET_SIGNING_CERTIFICATES);   // API 28 = minSdk
            List<String> digests = new ArrayList<>();
            if (pi.signingInfo != null) {
                Signature[] sigs = pi.signingInfo.hasMultipleSigners() ? pi.signingInfo.getApkContentsSigners() : pi.signingInfo.getSigningCertificateHistory();
                if (sigs != null) for (Signature sg : sigs) digests.add(AccessPolicy.sha256Hex(sg.toByteArray()));
            }
            boolean ok = AccessPolicy.packageVerified(false, installer, digests);
            if (!ok) OrielLog.w("PackageVerifier", pkg + " refused: not a system app, installer=" + installer + ", certificates=" + digests);
            return ok;
        } catch (Exception e) {
            return false;
        }
    }
}
