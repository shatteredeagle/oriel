// SPDX-License-Identifier: MIT
package org.oriel;

import android.content.ContentProvider;
import android.content.ContentValues;
import android.content.Context;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageManager;
import android.database.Cursor;
import android.database.MatrixCursor;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.net.Uri;
import android.os.Binder;
import android.os.ParcelFileDescriptor;
import android.provider.OpenableColumns;
import android.util.Log;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileNotFoundException;
import java.io.FileOutputStream;
import java.io.IOException;
import java.util.regex.Pattern;

/**
 * Cover art for Android Auto, the system UI and the Assistant: content://&lt;applicationId&gt;.covers/&lt;bookId&gt; (design 16.6).
 *
 * Files only, no network, no Qt: the core's CoverCache keeps 512 px covers at files/covers/&lt;server&gt;/&lt;bookId&gt;-512.img
 * (a downloaded book's own cover is copied into that slot by the core), and this provider streams them, so it works
 * before the core is up and offline. A cover that is not cached yet is a 404 (Auto shows its placeholder) and nudges the
 * core to fetch it. The uri carries no token and no server address, only the book id.
 *
 * Access: the provider is exported (Auto reads it from another process) but only callers that are part of the car and
 * media stack get bytes: this app, preinstalled or updated system apps (Android Auto, System UI, Bluetooth, the
 * Assistant, the shell for `adb shell content read`), and a short list of Google package names for devices where those
 * are not flagged as system apps. Other apps get a SecurityException. Covers are low risk, there is no listing and no
 * query, the id is validated, so the allow-list is a privacy default, not a security boundary.
 */
public final class CoverProvider extends ContentProvider {
    private static final String TAG = "OrielCovers";
    private static final Pattern ID = Pattern.compile("[A-Za-z0-9_-]{1,100}");
    private static final int WIDTH = 512;
    private static final long SCALE_ABOVE_BYTES = 600 * 1024;   // a downloaded original can be several MB: scale it for Binder and the car
    private static final String[] EXTRA_ALLOWED = {
        "com.google.android.projection.gearhead", "com.google.android.googlequicksearchbox", "com.google.android.carassistant",
        "com.google.android.apps.automotive.templates.host", "com.android.systemui", "com.android.bluetooth"
    };

    public static String authority(Context ctx) { return ctx.getPackageName() + ".covers"; }

    /** The artwork uri for a book, or null for an empty id. */
    public static Uri uriFor(Context ctx, String bookId) {
        if (bookId == null || !ID.matcher(bookId).matches()) return null;
        return new Uri.Builder().scheme("content").authority(authority(ctx)).appendPath(bookId).build();
    }

    @Override public boolean onCreate() { return true; }

    private File find(Uri uri) {
        if (uri.getPathSegments().size() != 1) return null;
        String id = uri.getLastPathSegment();
        if (id == null || !ID.matcher(id).matches()) return null;
        File root = new File(org.oriel.core.CoreHost.dataDir(getContext()), "covers");
        File[] servers = root.listFiles();
        File best = null;
        if (servers != null)
            for (File s : servers) {
                File f = new File(s, id + "-" + WIDTH + ".img");
                if (f.isFile() && f.length() > 0 && (best == null || f.lastModified() > best.lastModified())) best = f;
            }
        return best;
    }

    private void checkCaller() {
        Context ctx = getContext();
        String pkg = getCallingPackage();
        int uid = Binder.getCallingUid();
        if (uid == android.os.Process.myUid() || uid < android.os.Process.FIRST_APPLICATION_UID) return;   // this app, root, system
        if (pkg == null) throw new SecurityException("covers: unknown caller");
        for (String p : EXTRA_ALLOWED) if (p.equals(pkg)) return;
        try {
            ApplicationInfo ai = ctx.getPackageManager().getApplicationInfo(pkg, 0);
            if ((ai.flags & (ApplicationInfo.FLAG_SYSTEM | ApplicationInfo.FLAG_UPDATED_SYSTEM_APP)) != 0) return;
        } catch (PackageManager.NameNotFoundException e) { /* falls through */ }
        throw new SecurityException("covers: " + pkg + " is not allowed");
    }

    private static String sniff(File f) {
        byte[] h = new byte[12];
        try (FileInputStream in = new FileInputStream(f)) {
            int n = in.read(h);
            if (n >= 3 && (h[0] & 0xFF) == 0xFF && (h[1] & 0xFF) == 0xD8) return "image/jpeg";
            if (n >= 8 && (h[0] & 0xFF) == 0x89 && h[1] == 'P' && h[2] == 'N' && h[3] == 'G') return "image/png";
            if (n >= 12 && h[0] == 'R' && h[1] == 'I' && h[2] == 'F' && h[3] == 'F' && h[8] == 'W' && h[9] == 'E' && h[10] == 'B' && h[11] == 'P') return "image/webp";
        } catch (IOException e) { /* unknown */ }
        return "application/octet-stream";
    }

    @Override public String getType(Uri uri) {
        File f = find(uri);
        return f == null ? "image/*" : sniff(f);
    }

    @Override public ParcelFileDescriptor openFile(Uri uri, String mode) throws FileNotFoundException {
        if (!"r".equals(mode)) throw new SecurityException("covers are read only");
        checkCaller();
        File f = find(uri);
        if (f == null) {
            // Not cached yet: let the core fetch it for next time (idempotent, never blocks).
            try { org.oriel.core.CoreHost.ensureStarted(getContext()); } catch (RuntimeException e) { Log.w(TAG, "nudge failed: " + e); }
            throw new FileNotFoundException("no cover for " + uri.getLastPathSegment());
        }
        if (f.length() > SCALE_ABOVE_BYTES) {
            File s = scaled(f);
            if (s != null) f = s;
        }
        return ParcelFileDescriptor.open(f, ParcelFileDescriptor.MODE_READ_ONLY);
    }

    private File scaled(File src) {
        try {
            File dir = new File(getContext().getCacheDir(), "auto-covers");
            dir.mkdirs();
            File out = new File(dir, src.getName().replace(".img", ".jpg"));
            if (out.isFile() && out.lastModified() >= src.lastModified()) return out;
            BitmapFactory.Options o = new BitmapFactory.Options();
            o.inJustDecodeBounds = true;
            BitmapFactory.decodeFile(src.getPath(), o);
            int sample = 1;
            while (Math.max(o.outWidth, o.outHeight) / (sample * 2) >= WIDTH) sample *= 2;
            o = new BitmapFactory.Options();
            o.inSampleSize = sample;
            Bitmap b = BitmapFactory.decodeFile(src.getPath(), o);
            if (b == null) return null;
            int max = Math.max(b.getWidth(), b.getHeight());
            if (max > WIDTH) {
                float k = WIDTH / (float) max;
                Bitmap t = Bitmap.createScaledBitmap(b, Math.max(1, Math.round(b.getWidth() * k)), Math.max(1, Math.round(b.getHeight() * k)), true);
                b.recycle();
                b = t;
            }
            File tmp = new File(dir, out.getName() + ".part");
            try (FileOutputStream fo = new FileOutputStream(tmp)) { b.compress(Bitmap.CompressFormat.JPEG, 88, fo); }
            b.recycle();
            if (!tmp.renameTo(out)) return null;
            return out;
        } catch (IOException | RuntimeException e) {
            Log.w(TAG, "scaling failed: " + e);
            return null;
        }
    }

    /** Some clients ask for _display_name and _size before they open the stream. */
    @Override public Cursor query(Uri uri, String[] projection, String selection, String[] selectionArgs, String sortOrder) {
        checkCaller();
        File f = find(uri);
        if (f == null) return null;
        MatrixCursor c = new MatrixCursor(new String[] {OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE});
        c.addRow(new Object[] {uri.getLastPathSegment(), f.length()});
        return c;
    }

    @Override public Uri insert(Uri uri, ContentValues values) { throw new UnsupportedOperationException("read only"); }
    @Override public int delete(Uri uri, String selection, String[] selectionArgs) { throw new UnsupportedOperationException("read only"); }
    @Override public int update(Uri uri, ContentValues values, String selection, String[] selectionArgs) { throw new UnsupportedOperationException("read only"); }
}
