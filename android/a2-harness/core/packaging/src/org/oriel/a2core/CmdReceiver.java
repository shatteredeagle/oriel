// SPDX-License-Identifier: MIT
package org.oriel.a2core;

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.util.Log;

import org.oriel.core.CoreHost;
import org.oriel.core.TokenVaultSelfTest;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileWriter;
import java.nio.charset.StandardCharsets;

/**
 * THROWAWAY test driver. {@code adb shell am broadcast -n org.oriel.a2core/.CmdReceiver --es cmd <name> [--es arg <x>]}.
 * Results go to logcat, tag ORIELA2C. Never logs a secret. Commands:
 *   ensure              CoreHost.ensureStarted, then wait up to 30 s for READY and log the time
 *   vaulttest           TokenVaultSelfTest (Keystore, on device)
 *   vaultput / vaultget / vaultrm   round trip of the dummy entry "a2:roundtrip" across app restarts
 *   seedsession         files/abs.tok + arg=<server url> -> vault entry <user>@<url> and core-session.ini (user "dev")
 *   lastplayed          CoreHost.lastPlayed read from disk (works with the core down)
 *   core <status|record id pos|exit>   forwards a command to the native service (a2-cmd.txt)
 */
public class CmdReceiver extends BroadcastReceiver {
    static final String TAG = "ORIELA2C";

    @Override
    public void onReceive(Context ctx, Intent intent) {
        final String cmd = intent.getStringExtra("cmd") == null ? "" : intent.getStringExtra("cmd");
        final String arg = intent.getStringExtra("arg") == null ? "" : intent.getStringExtra("arg");
        final Context app = ctx.getApplicationContext();
        final PendingResult pr = goAsync();
        new Thread(() -> {
            try { run(app, cmd, arg); } catch (Throwable t) { Log.e(TAG, cmd + " threw " + t); }
            pr.finish();
        }, "a2-cmd").start();
    }

    static void run(Context ctx, String cmd, String arg) throws Exception {
        switch (cmd) {
            case "ensure": {
                long t0 = android.os.SystemClock.elapsedRealtime();
                boolean already = CoreHost.ensureStarted(ctx);
                boolean ok = already || CoreHost.awaitReady(30000);
                Log.i(TAG, "ensure: ready=" + ok + " alreadyReady=" + already + " waitMs=" + (android.os.SystemClock.elapsedRealtime() - t0)
                        + " coreReadyAfterMs=" + CoreHost.readyAfterMs() + " state=" + CoreHost.state() + " failure=" + CoreHost.failure()
                        + " pid=" + android.os.Process.myPid());
                break;
            }
            case "vaulttest":
                for (String line : TokenVaultSelfTest.run(ctx).split("\n")) Log.i(TAG, "vaulttest: " + line);
                break;
            case "vaultput":
                Log.i(TAG, "vaultput: err='" + org.oriel.core.TokenVault.write(ctx, "a2:roundtrip", "dummy-token-" + arg) + "'");
                break;
            case "vaultget": {
                String v = org.oriel.core.TokenVault.read(ctx, "a2:roundtrip");
                Log.i(TAG, "vaultget: found=" + (v != null) + " matches=" + (("dummy-token-" + arg).equals(v)));
                break;
            }
            case "vaultrm":
                Log.i(TAG, "vaultrm: err='" + org.oriel.core.TokenVault.remove(ctx, "a2:roundtrip") + "'");
                break;
            case "seedsession": {
                File tok = new File(ctx.getFilesDir(), "abs.tok");
                String t;
                try (FileInputStream in = new FileInputStream(tok)) { t = new String(in.readAllBytes(), StandardCharsets.UTF_8).trim(); }
                String err = org.oriel.core.TokenVault.write(ctx, "dev@" + arg, t);
                try (FileWriter w = new FileWriter(new File(ctx.getFilesDir(), "core-session.ini"))) {
                    w.write("[server]\nurl=" + arg + "\nusername=dev\n");
                }
                tok.delete();   // the plaintext copy used for seeding must not stay on disk
                Log.i(TAG, "seedsession: err='" + err + "' plaintextRemoved=" + !tok.exists());
                break;
            }
            case "lastplayed":
                Log.i(TAG, "lastplayed: " + CoreHost.lastPlayed(ctx));
                break;
            case "core": {
                try (FileWriter w = new FileWriter(new File(CoreHost.dataDir(ctx), "a2-cmd.txt"))) { w.write(arg); }
                Log.i(TAG, "core: queued '" + arg.split(" ")[0] + "'");
                break;
            }
            default:
                Log.w(TAG, "unknown cmd " + cmd);
        }
    }
}
