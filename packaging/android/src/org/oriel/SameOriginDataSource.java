// SPDX-License-Identifier: MIT
package org.oriel;

import android.net.Uri;
import androidx.annotation.Nullable;
import androidx.media3.common.C;
import androidx.media3.datasource.BaseDataSource;
import androidx.media3.datasource.DataSource;
import androidx.media3.datasource.DataSpec;
import androidx.media3.datasource.HttpDataSource;
import java.io.IOException;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.util.Collections;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

/**
 * The player's http source (R3S-2). Replaces DefaultHttpDataSource, whose redirect handling re-applies the default request
 * properties (Authorization, X-Oriel-Session, the Access token) on every hop to any host and, with cross-protocol redirects
 * allowed, follows https to http. SafeHttp follows a redirect only inside one origin. Range reads and error types follow
 * DefaultHttpDataSource closely enough for ExoPlayer's retry and seek logic.
 */
final class SameOriginDataSource extends BaseDataSource {
    /** Holds the credentials and makes sources; one per player, the properties are swapped as a whole. */
    static final class Factory implements DataSource.Factory {
        private volatile Map<String, String> props = Collections.emptyMap();
        void setDefaultRequestProperties(Map<String, String> p) { props = p == null ? Collections.<String, String>emptyMap() : new LinkedHashMap<>(p); }
        @Override public DataSource createDataSource() { return new SameOriginDataSource(props); }
    }

    private static final int CONNECT_MS = 8000, READ_MS = 8000;

    private final Map<String, String> props;
    @Nullable private DataSpec spec;
    @Nullable private HttpURLConnection conn;
    @Nullable private InputStream in;
    private long remaining;
    private boolean opened;

    private SameOriginDataSource(Map<String, String> props) {
        super(/* isNetwork= */ true);
        this.props = props;
    }

    @Override public long open(DataSpec dataSpec) throws HttpDataSource.HttpDataSourceException {
        spec = dataSpec;
        transferInitializing(dataSpec);
        try {
            URL url = new URL(dataSpec.uri.toString());
            HttpURLConnection c = SafeHttp.open(url, props, dataSpec.position, dataSpec.length == C.LENGTH_UNSET ? -1 : dataSpec.length, CONNECT_MS, READ_MS);
            conn = c;
            int code = c.getResponseCode();
            if (code < 200 || code > 299) {
                Map<String, List<String>> h = c.getHeaderFields();
                String msg = c.getResponseMessage();
                closeQuietly();
                throw new HttpDataSource.InvalidResponseCodeException(code, msg, null, h == null ? Collections.<String, List<String>>emptyMap() : h, dataSpec, new byte[0]);
            }
            long skip = (code == 200 && dataSpec.position != 0) ? dataSpec.position : 0;   // the server ignored the Range
            long len = c.getContentLengthLong();
            if (dataSpec.length != C.LENGTH_UNSET) remaining = dataSpec.length;
            else remaining = len >= 0 ? len - skip : C.LENGTH_UNSET;
            in = c.getInputStream();
            while (skip > 0) {
                long n = in.skip(skip);
                if (n <= 0) {
                    if (in.read() < 0) throw new IOException("short body");
                    n = 1;
                }
                skip -= n;
            }
        } catch (HttpDataSource.HttpDataSourceException e) {
            throw e;
        } catch (IOException e) {
            closeQuietly();
            throw HttpDataSource.HttpDataSourceException.createForIOException(e, dataSpec, HttpDataSource.HttpDataSourceException.TYPE_OPEN);
        }
        opened = true;
        transferStarted(dataSpec);
        return remaining;
    }

    @Override public int read(byte[] buffer, int offset, int length) throws HttpDataSource.HttpDataSourceException {
        if (length == 0) return 0;
        if (remaining == 0) return C.RESULT_END_OF_INPUT;
        try {
            int want = remaining == C.LENGTH_UNSET ? length : (int) Math.min(length, remaining);
            int n = in.read(buffer, offset, want);
            if (n < 0) return C.RESULT_END_OF_INPUT;
            if (remaining != C.LENGTH_UNSET) remaining -= n;
            bytesTransferred(n);
            return n;
        } catch (IOException e) {
            throw HttpDataSource.HttpDataSourceException.createForIOException(e, spec, HttpDataSource.HttpDataSourceException.TYPE_READ);
        }
    }

    @Nullable @Override public Uri getUri() { return spec == null ? null : spec.uri; }

    @Override public Map<String, List<String>> getResponseHeaders() {
        Map<String, List<String>> h = conn == null ? null : conn.getHeaderFields();
        return h == null ? Collections.<String, List<String>>emptyMap() : h;
    }

    @Override public void close() {
        try {
            closeQuietly();
        } finally {
            if (opened) {
                opened = false;
                transferEnded();
            }
        }
    }

    private void closeQuietly() {
        try {
            if (in != null) in.close();
        } catch (IOException ignored) { /* closing */ }
        in = null;
        if (conn != null) conn.disconnect();
        conn = null;
    }
}
