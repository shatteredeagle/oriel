#!/bin/sh
# SPDX-License-Identifier: MIT
# THROWAWAY A0 spike: swipe-away test. Usage: swipe-test.sh <adb-serial>
# Needs ABS_TOKEN_FILE and ABS_URL and ABS_ITEM, ABS_INO in the environment. Never prints the token.
set -u
SER=$1; P=org.orielspike
A="adb -s $SER"
URL="$ABS_URL/api/items/$ABS_ITEM/file/$ABS_INO?token=$(cat "$ABS_TOKEN_FILE")"
$A shell am force-stop $P; $A logcat -c
$A shell "am start-foreground-service -n $P/.SpikePlaybackService --es url '$URL'" >/dev/null
sleep 3
$A shell am start -n $P/org.qtproject.qt.android.bindings.QtActivity >/dev/null; sleep 4
$A shell "am start-foreground-service -n $P/org.orielspike.SpikeQtService" >/dev/null; sleep 6
echo "--- before swipe:"; $A shell "ps -A -o PID,NAME | grep orielspike"
$A shell dumpsys activity services $P | grep -E "startForegroundCount|isForeground" | head -2
$A shell dumpsys media_session | grep -A0 "package=$P"
$A shell input keyevent KEYCODE_APP_SWITCH; sleep 2
$A shell input swipe 540 1300 540 100 120; sleep 8
echo "--- after swipe:"; $A shell "ps -A -o PID,NAME | grep orielspike"
$A logcat -d -s ORIELSPIKE | grep -E "onTaskRemoved|isPlaying|isPlaying|CORE heartbeat" | tail -4 | cut -c40-200
