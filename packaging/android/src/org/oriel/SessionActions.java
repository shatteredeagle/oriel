// SPDX-License-Identifier: MIT
package org.oriel;

import android.content.Context;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import androidx.media3.common.Player;
import androidx.media3.session.CommandButton;
import androidx.media3.session.MediaConstants;
import androidx.media3.session.MediaSession;
import androidx.media3.session.SessionCommand;
import androidx.media3.session.SessionCommands;
import com.google.common.collect.ImmutableList;
import java.util.Locale;

/**
 * The extra buttons of the session for the car and the media notification (design 16.5): skip back and forward by 30 s
 * in the secondary back and forward slots, and speed, sleep timer and bookmark in the overflow. All five are session
 * commands, because Media3 mirrors only those to the platform session as custom actions (which is what Android Auto
 * reads); a button bound to a player command (seek back) shows up there only as the REWIND action bit, which the car
 * does not draw. Verified with dumpsys media_session on 2026-12-18. Main thread only. The state (speed, sleep) comes from the core through SessionModel; the
 * buttons only send commands, they never change anything by themselves.
 */
final class SessionActions {
    static final String ACT_BACK = "org.oriel.action.BACK30";
    static final String ACT_FORWARD = "org.oriel.action.FORWARD30";
    static final String ACT_SPEED = "org.oriel.action.SPEED";
    static final String ACT_SLEEP = "org.oriel.action.SLEEP";
    static final String ACT_BOOKMARK = "org.oriel.action.BOOKMARK";
    static final double[] RATES = {1.0, 1.25, 1.5, 1.75, 2.0};
    static final int[] SLEEP_MINUTES = {15, 30, 60};
    static final double SKIP_SEC = 30;
    static final long FLASH_MS = 3000;     // "Bookmarked": the car has no toast, so the label is the confirmation

    private final Context ctx;
    private final SessionModel m;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private MediaSession session;
    private long bookmarkUntil;
    private String lastSignature = "";

    SessionActions(Context ctx, SessionModel m) { this.ctx = ctx.getApplicationContext(); this.m = m; }

    void bind(MediaSession s) { session = s; refresh(); }

    static SessionCommands withCommands(SessionCommands base) {
        SessionCommands.Builder b = base.buildUpon();
        for (String a : new String[] {ACT_BACK, ACT_FORWARD, ACT_SPEED, ACT_SLEEP, ACT_BOOKMARK}) b.add(new SessionCommand(a, Bundle.EMPTY));
        return b.build();
    }

    /**
     * Session extras: keep the previous and next chapter slots reserved, so the car layout does not jump when a book has
     * one chapter or sits on its first or last one (the reserved slots are blank rather than filled by custom buttons).
     */
    static Bundle sessionExtras(Bundle base) {
        Bundle b = base == null ? new Bundle() : new Bundle(base);
        b.putBoolean(MediaConstants.EXTRAS_KEY_SLOT_RESERVATION_SEEK_TO_NEXT, true);
        b.putBoolean(MediaConstants.EXTRAS_KEY_SLOT_RESERVATION_SEEK_TO_PREV, true);
        return b;
    }

    static boolean handles(SessionCommand c) {
        return c.commandCode == SessionCommand.COMMAND_CODE_CUSTOM && c.customAction != null && c.customAction.startsWith("org.oriel.action.");
    }

    /** Applies a button press: sends the command to the core. */
    void run(String action) {
        switch (action) {
            case ACT_BACK:
                NativeBridge.command(NativeBridge.CMD_SEEK_BY, -SKIP_SEC);
                break;
            case ACT_FORWARD:
                NativeBridge.command(NativeBridge.CMD_SEEK_BY, SKIP_SEC);
                break;
            case ACT_SPEED:
                NativeBridge.command(NativeBridge.CMD_SET_RATE, nextRate(m.rate));
                break;
            case ACT_SLEEP: {
                int next = nextSleep(m.sleepMode, m.sleepRemainingSec, m.sleepSelectedMin);
                m.sleepSelectedMin = next > 0 ? next : 0;
                NativeBridge.command(NativeBridge.CMD_SLEEP, next);
                break;
            }
            case ACT_BOOKMARK:
                NativeBridge.command(NativeBridge.CMD_BOOKMARK, 0);
                bookmarkUntil = System.currentTimeMillis() + FLASH_MS;
                handler.postDelayed(new Runnable() { public void run() { refresh(); } }, FLASH_MS + 50);
                break;
            default: break;
        }
        refresh();
    }

    static double nextRate(double current) {
        for (double r : RATES) if (r > current + 0.01) return r;
        return RATES[0];
    }

    /** The argument for CMD_SLEEP after the current state: 15, 30, 60 minutes, then end of chapter (-1), then off (0). */
    static int nextSleep(int mode, int remainingSec, int selectedMin) {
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

    private String str(String name, Object... args) {
        int id = ctx.getResources().getIdentifier(name, "string", ctx.getPackageName());
        return args.length == 0 ? ctx.getString(id) : ctx.getString(id, args);
    }

    private int drawable(String name) { return ctx.getResources().getIdentifier(name, "drawable", ctx.getPackageName()); }

    static String rateText(double r) {
        String s = String.format(Locale.ROOT, "%.2f", r);
        s = s.replaceAll("0+$", "").replaceAll("\\.$", "");
        return s + "x";
    }

    static int speedIcon(double r) {
        if (r < 1.1) return CommandButton.ICON_PLAYBACK_SPEED_1_0;
        if (r < 1.4) return CommandButton.ICON_PLAYBACK_SPEED_1_2;
        if (r < 1.65) return CommandButton.ICON_PLAYBACK_SPEED_1_5;
        if (r < 1.9) return CommandButton.ICON_PLAYBACK_SPEED_1_8;
        return CommandButton.ICON_PLAYBACK_SPEED_2_0;
    }

    private boolean flashing() { return System.currentTimeMillis() < bookmarkUntil; }

    ImmutableList<CommandButton> buttons() {
        String sleepLabel = m.sleepMode == 1 ? str("oriel_act_sleep_min", Math.max(1, (m.sleepRemainingSec + 59) / 60))
            : m.sleepMode == 2 ? str("oriel_act_sleep_chapter") : str("oriel_act_sleep");
        return ImmutableList.of(
            new CommandButton.Builder(CommandButton.ICON_SKIP_BACK_30).setSessionCommand(new SessionCommand(ACT_BACK, Bundle.EMPTY))
                .setDisplayName(str("oriel_act_back30")).setSlots(CommandButton.SLOT_BACK_SECONDARY, CommandButton.SLOT_OVERFLOW).build(),
            new CommandButton.Builder(CommandButton.ICON_SKIP_FORWARD_30).setSessionCommand(new SessionCommand(ACT_FORWARD, Bundle.EMPTY))
                .setDisplayName(str("oriel_act_forward30")).setSlots(CommandButton.SLOT_FORWARD_SECONDARY, CommandButton.SLOT_OVERFLOW).build(),
            new CommandButton.Builder(speedIcon(m.rate)).setSessionCommand(new SessionCommand(ACT_SPEED, Bundle.EMPTY))
                .setDisplayName(str("oriel_act_speed", rateText(m.rate))).setSlots(CommandButton.SLOT_OVERFLOW).build(),
            new CommandButton.Builder(CommandButton.ICON_UNDEFINED).setSessionCommand(new SessionCommand(ACT_SLEEP, Bundle.EMPTY))
                .setCustomIconResId(drawable(m.sleepMode == 0 ? "ic_oriel_sleep_off" : "ic_oriel_sleep_on"))
                .setDisplayName(sleepLabel).setSlots(CommandButton.SLOT_OVERFLOW).build(),
            new CommandButton.Builder(flashing() ? CommandButton.ICON_BOOKMARK_FILLED : CommandButton.ICON_BOOKMARK_UNFILLED)
                .setSessionCommand(new SessionCommand(ACT_BOOKMARK, Bundle.EMPTY))
                .setDisplayName(str(flashing() ? "oriel_act_bookmarked" : "oriel_act_bookmark")).setSlots(CommandButton.SLOT_OVERFLOW).build());
    }

    /** Republishes the buttons when what they show changed (speed, sleep state, the bookmark flash). */
    void refresh() {
        if (session == null) return;
        String sig = rateText(m.rate) + "|" + m.sleepMode + "|" + ((m.sleepRemainingSec + 59) / 60) + "|" + flashing();
        if (sig.equals(lastSignature)) return;
        lastSignature = sig;
        session.setMediaButtonPreferences(buttons());
    }
}
