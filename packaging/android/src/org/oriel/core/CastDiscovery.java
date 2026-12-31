// SPDX-License-Identifier: MIT
package org.oriel.core;

import android.content.Context;
import android.net.nsd.NsdManager;
import android.net.nsd.NsdServiceInfo;
import android.net.wifi.WifiManager;
import android.util.Log;

import java.net.Inet4Address;
import java.net.InetAddress;
import java.nio.charset.StandardCharsets;
import java.util.ArrayDeque;
import java.util.HashMap;
import java.util.Map;

/**
 * Browses `_googlecast._tcp` with the platform's NsdManager (no Google Play services) and reports devices to C++
 * (src/cast/android/android_cast_discovery.cpp). Runs in the :core process. Started only while the cast picker is open.
 *
 * NsdManager resolves one service at a time, so found services are queued and resolved in turn.
 */
public final class CastDiscovery {
    private static final String TAG = "OrielCast";
    private static final String TYPE = "_googlecast._tcp";

    private static NsdManager manager;
    private static NsdManager.DiscoveryListener listener;
    private static final ArrayDeque<NsdServiceInfo> queue = new ArrayDeque<>();
    private static final Map<String, String> idByServiceName = new HashMap<>();
    private static boolean resolving;
    private static WifiManager.MulticastLock multicastLock;

    private CastDiscovery() {}

    /** Called by C++ (the Qt thread); native callbacks come back on NsdManager's thread. */
    public static synchronized void start(Context ctx) {
        if (listener != null) return;
        try {
            manager = (NsdManager) ctx.getApplicationContext().getSystemService(Context.NSD_SERVICE);
            if (manager == null) { nativeAvailability(false); return; }
            // Before Android 13 (and on some later builds) the platform delivers mDNS answers to an app only while it holds a
            // multicast lock; the permission alone does not acquire it.
            WifiManager wifi = (WifiManager) ctx.getApplicationContext().getSystemService(Context.WIFI_SERVICE);
            if (wifi != null) {
                multicastLock = wifi.createMulticastLock("oriel-cast");
                multicastLock.setReferenceCounted(false);
                multicastLock.acquire();
            }
            listener = new NsdManager.DiscoveryListener() {
                @Override public void onDiscoveryStarted(String t) { nativeAvailability(true); }
                @Override public void onStartDiscoveryFailed(String t, int code) {
                    Log.w(TAG, "discovery start failed " + code);
                    synchronized (CastDiscovery.class) { listener = null; releaseLock(); }
                    nativeAvailability(false);
                }
                @Override public void onStopDiscoveryFailed(String t, int code) { }
                @Override public void onDiscoveryStopped(String t) { }
                @Override public void onServiceFound(NsdServiceInfo info) { enqueue(info); }
                @Override public void onServiceLost(NsdServiceInfo info) {
                    final String id;
                    synchronized (CastDiscovery.class) { id = idByServiceName.remove(info.getServiceName()); }
                    if (id != null) nativeLost(id);
                }
            };
            manager.discoverServices(TYPE, NsdManager.PROTOCOL_DNS_SD, listener);
        } catch (RuntimeException e) {   // SecurityException when the local network permission is missing, IllegalArgumentException ...
            Log.w(TAG, "discovery not started: " + e.getClass().getSimpleName());
            listener = null;
            releaseLock();
            nativeAvailability(false);
        }
    }

    private static void releaseLock() {
        try { if (multicastLock != null && multicastLock.isHeld()) multicastLock.release(); } catch (RuntimeException ignored) { }
        multicastLock = null;
    }

    public static synchronized void stop() {
        if (listener == null || manager == null) return;
        try { manager.stopServiceDiscovery(listener); } catch (RuntimeException ignored) { }
        listener = null;
        releaseLock();
        queue.clear();
        resolving = false;
    }

    private static synchronized void enqueue(NsdServiceInfo info) {
        queue.add(info);
        next();
    }

    private static synchronized void next() {
        if (resolving || queue.isEmpty() || manager == null) return;
        final NsdServiceInfo todo = queue.poll();
        resolving = true;
        try {
            manager.resolveService(todo, new NsdManager.ResolveListener() {
                @Override public void onResolveFailed(NsdServiceInfo info, int code) { done(); }
                @Override public void onServiceResolved(NsdServiceInfo info) { report(info); done(); }
            });
        } catch (RuntimeException e) {
            done();
        }
    }

    private static synchronized void done() {
        resolving = false;
        next();
    }

    private static void report(NsdServiceInfo info) {
        InetAddress host = info.getHost();
        if (host == null) return;
        String addr = host.getHostAddress();
        if (!(host instanceof Inet4Address)) return;   // a Cast device answers on its IPv4 address; link-local IPv6 needs a scope id
        Map<String, byte[]> txt = info.getAttributes();
        String id = text(txt, "id");
        String name = text(txt, "fn");
        String model = text(txt, "md");
        if (name.isEmpty()) name = info.getServiceName();
        if (id.isEmpty()) id = addr + ":" + info.getPort();
        synchronized (CastDiscovery.class) { idByServiceName.put(info.getServiceName(), id); }
        nativeFound(id, name, model, addr, info.getPort());
    }

    private static String text(Map<String, byte[]> txt, String key) {
        if (txt == null) return "";
        byte[] v = txt.get(key);
        return v == null ? "" : new String(v, StandardCharsets.UTF_8);
    }

    // Registered from C++ (QJniEnvironment::registerNativeMethods).
    private static native void nativeFound(String id, String name, String model, String host, int port);
    private static native void nativeLost(String id);
    private static native void nativeAvailability(boolean ok);
}
