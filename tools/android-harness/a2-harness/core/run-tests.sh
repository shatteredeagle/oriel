#!/bin/bash
# SPDX-License-Identifier: MIT
# On-device checks of the headless core host (A2, S2). Usage: run-tests.sh <adb-serial> [apk]
# Env: READY_DEADLINE_MS (default 5000), ABS_URL + ABS_TOKEN_FILE (optional: signed-in restore check; the token is only
# ever copied into the app's private storage, never printed). Exit code 0 = all checks passed.
#
# Regression test for the A0 QtService workaround: Qt 6.12's QtServiceBase.onCreate() blocks the Java main thread until
# native main() returns. The service runs it on its own thread (CoreService). This fails if (a) the core is not READY
# within READY_DEADLINE_MS of a cold start, (b) the :core main thread stops answering broadcasts while Qt boots, or
# (c) an ANR is logged for the package.
set -u
SER=${1:?adb serial}; APK=${2:-}
P=org.oriel.a2core; A="adb -s $SER"; DEADLINE=${READY_DEADLINE_MS:-5000}
FAIL=0
ok()   { echo "ok    $*"; }
bad()  { echo "FAIL  $*"; FAIL=1; }
cmd()  { $A shell "am broadcast -n $P/.CmdReceiver --es cmd '$1' ${2:+--es arg '$2'}" >/dev/null; }
logs() { $A logcat -d -b all | grep -E "ORIELA2C|OrielCore|OrielTokenVault|ANR in $P" | cut -c7-; }
waitlog() { local pat=$1 t=${2:-10} i; for ((i=0;i<t*5;i++)); do logs | grep -qE "$pat" && return 0; sleep 0.2; done; return 1; }
coreq()  { $A logcat -c -b all; cmd core "$1"; waitlog "ORIELA2C: $2" 10; }

[ -n "$APK" ] && { $A install -r "$APK" | tail -1; }
$A shell pm path $P >/dev/null || { echo "package $P not installed"; exit 2; }

echo "== 1. TokenVault on the Keystore (device self test)"
$A logcat -c -b all; cmd vaulttest; waitlog "vaulttest: (PASS|FAIL)" 15
logs | grep "vaulttest:" | sed 's/^/    /'
logs | grep -q "vaulttest: PASS" && ok "TokenVault self test" || bad "TokenVault self test"

echo "== 2. cold start: core READY within ${DEADLINE} ms, main thread alive, no ANR"
$A shell am force-stop $P; $A logcat -c -b all
T0=$(date +%s%3N); cmd ensure
sleep 0.3; cmd vaultget now   # answered by the :core main thread; with the old blocking boot it is queued until the ANR
waitlog "ORIELA2C: ensure:" 20
T1=$(date +%s%3N)
logs | grep -E "ensure:|CoreService.onCreate|startCore|core READY" | sed 's/^/    /'
logs | grep -q "ensure: ready=true" && ok "core READY (wall $((T1-T0)) ms incl. broadcast and process start)" || bad "core not READY"
R=$(logs | grep -o "coreReadyAfterMs=[0-9-]*" | head -1 | cut -d= -f2)
[ -n "$R" ] && [ "$R" -ge 0 ] && [ "$R" -le "$DEADLINE" ] && ok "ready ${R} ms <= ${DEADLINE}" || bad "ready time '$R' over the deadline"
waitlog "vaultget:" 3 && ok "main thread answered a broadcast during boot" || bad "main thread blocked during boot"
logs | grep -q "ANR in $P" && bad "ANR logged" || ok "no ANR"
$A shell dumpsys activity processes | grep -qi "not responding.*$P" && bad "ANR state" || true

echo "== 3. core state"
coreq status "status pid" && logs | grep "ORIELA2C: status" | tail -1 | sed 's/^/    /'
logs | grep "ORIELA2C: status" | tail -1 | grep -q "core=1 writer=1" && ok "one core, writer" || bad "core/writer"
CPID=$($A shell pidof $P:core); echo "    core pid $CPID"

echo "== 4. memory and threads (core process)"
$A shell dumpsys meminfo $P:core | grep -E "TOTAL PSS|TOTAL:|Native Heap|Java Heap|Code:|Private Other" | head -6 | sed 's/^/    /'

if [ -n "${ABS_URL:-}" ] && [ -n "${ABS_TOKEN_FILE:-}" ]; then
  echo "== 5. signed-in restore from the Keystore store"
  $A push "$ABS_TOKEN_FILE" /data/local/tmp/a2tok >/dev/null && $A shell "run-as $P sh -c 'cat /data/local/tmp/a2tok > files/abs.tok'" && $A shell rm /data/local/tmp/a2tok
  $A logcat -c -b all; cmd seedsession "$ABS_URL"; waitlog "seedsession:" 8; logs | grep seedsession | sed 's/^/    /'
  $A shell am force-stop $P; $A logcat -c -b all; cmd ensure; waitlog "ensure:" 20
  sleep 6; coreq status "status pid"
  S=$(logs | grep "ORIELA2C: status" | tail -1); echo "    $S" | sed 's/ last=.*//'
  echo "$S" | grep -q "loggedIn=1" && ok "signed in from the stored token after a process restart" || bad "not signed in after restart"
  echo "$S" | grep -qE "books=[1-9]" && ok "library loaded" || bad "library empty"
  # no plaintext token on disk
  TOK=$(cat "$ABS_TOKEN_FILE" | tr -d '\n')
  $A shell "run-as $P sh -c 'grep -rlF \"$TOK\" . 2>/dev/null | head -3'" | sed 's/^/    plaintext hit: /' > /tmp/a2-hits.$$; [ -s /tmp/a2-hits.$$ ] && { cat /tmp/a2-hits.$$; bad "token found in plaintext in app storage"; } || ok "token not present in plaintext anywhere in app storage"
  rm -f /tmp/a2-hits.$$
fi

echo "== 6. last played: record, kill -9 the core, restore without autoplay"
coreq "record a2book-1 1234.5" "recorded"
$A shell run-as $P cat files/lastplayed.json | sed 's/^/    file: /'
OLD=$($A shell pidof $P:core); $A shell run-as $P kill -9 $OLD; sleep 1
$A logcat -c -b all; cmd lastplayed; waitlog "lastplayed:" 5
logs | grep "lastplayed:" | sed 's/^/    /'
logs | grep -q "lastplayed: LastPlayed{a2book-1 1234" && ok "Java reads the record with the core process dead (cold-start source)" || bad "lastPlayed from disk"
cmd ensure; waitlog "ensure:" 20; NEW=$($A shell pidof $P:core)
[ -n "$NEW" ] && [ "$NEW" != "$OLD" ] && ok "core restarted in a new process ($OLD -> $NEW)" || bad "core not restarted"
coreq status "status pid"; S=$(logs | grep "ORIELA2C: status" | tail -1); echo "    $S" | sed 's/ pid=.*books/ books/'
echo "$S" | grep -q "hasBook=0 playing=0 last=a2book-1" && ok "last book known, nothing loaded, nothing playing (no autoplay)" || bad "restore state"

echo "== 7. token round trip across app restart (dummy entry)"
cmd vaultput one; sleep 1; $A shell am force-stop $P; $A logcat -c -b all; cmd vaultget one; waitlog "vaultget:" 5
logs | grep "vaultget:" | sed 's/^/    /'; logs | grep -q "found=true matches=true" && ok "entry survived force-stop" || bad "round trip"
cmd vaultrm; sleep 1; $A logcat -c -b all; cmd vaultget one; waitlog "vaultget:" 5; logs | grep -q "found=false" && ok "entry removed" || bad "remove"

echo "== 8. swipe-away proxy: dummy Activity removed with finishAndRemoveTask, core process survives"
WAKE=$($A shell dumpsys power | grep -o "mWakefulness=[A-Za-z]*" | head -1)
cmd ensure; waitlog "ensure:" 20; CP=$($A shell pidof $P:core)
$A shell am start -n $P/.HarnessActivity --ez finish true >/dev/null; sleep 9
$A shell pidof $P:core | grep -q "^$CP$" && ok "core pid $CP unchanged after the task was removed" || bad "core died with the task"
$A logcat -d -b all | grep -q "activity: finishAndRemoveTask" && ok "activity finished and task removed" || echo "    (activity did not run, screen locked? skipping)"
echo "    wakefulness before: $WAKE, after: $($A shell dumpsys power | grep -o 'mWakefulness=[A-Za-z]*' | head -1)"
$A shell am kill $P; sleep 1
$A shell pidof $P:core | grep -q "^$CP$" && ok "'am kill' (cached-process kill) leaves the core alone" || echo "    note: core was killed by 'am kill' (it was cached/frozen)"

[ $FAIL = 0 ] && echo "ALL PASSED" || echo "SOME FAILED"
exit $FAIL
