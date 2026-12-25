// SPDX-License-Identifier: MIT
package org.oriel.core;

import java.io.ByteArrayInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.Arrays;
import java.util.Random;

public class StreamsTest {
    static int fails = 0;
    static void check(String n, boolean ok) { if (!ok) { fails++; System.out.println("FAIL: " + n); } }

    public static void main(String[] a) throws Exception {
        check("empty", Streams.readAll(new ByteArrayInputStream(new byte[0])).length == 0);
        byte[] big = new byte[100_000];
        new Random(7).nextBytes(big);
        check("100 KB round trip", Arrays.equals(big, Streams.readAll(new ByteArrayInputStream(big))));
        // a stream that hands out one byte per read and reports nothing available
        InputStream slow = new InputStream() {
            int i = 0;
            @Override public int read() { return i < 300 ? (i++ & 0xff) : -1; }
            @Override public int read(byte[] b, int off, int len) { int c = read(); if (c < 0) return -1; b[off] = (byte) c; return 1; }
            @Override public int available() { return 0; }
        };
        check("one byte per read", Streams.readAll(slow).length == 300);
        InputStream bad = new InputStream() { @Override public int read() throws IOException { throw new IOException("boom"); } };
        boolean threw = false;
        try { Streams.readAll(bad); } catch (IOException e) { threw = true; }
        check("IOException propagates", threw);
        if (fails > 0) { System.out.println(fails + " failure(s)"); System.exit(1); }
        System.out.println("StreamsTest ok");
    }
}
