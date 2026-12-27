#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Oriel Android emulator smoke test. See README.md.
#   run.sh [--api N] [--no-build] [--keep-emulator] [--reuse-emulator]   (reuse: use an already running emulator-5554, uninstalling the app first)
#   --api N (or ORIEL_EMU_API=N): run on Android API N (default 34; 28 is minSdk). Uses AVD oriel_smoke_apiN (created on first use, the
#   system image system-images;android-N;google_apis;x86_64 is installed with sdkmanager when missing). The 34 AVD stays oriel_smoke.
# Needs: Android SDK (emulator, platform-tools, a google_apis x86_64 image), python3, tesseract, /dev/kvm.
# SAFETY: every adb call goes through `A`, which always passes -s $SERIAL (emulator-5554, or ORIEL_EMU_PORT). Nothing here touches a real phone.
set -uo pipefail

HERE=$(cd "$(dirname "$0")" && pwd)
SDK=${ANDROID_SDK_ROOT:-$HOME/Android/Sdk}
CACHE=${ORIEL_EMU_CACHE:-$HOME/.cache/oriel-emu}
APKS=${ORIEL_EMU_APKS:-$CACHE/apks}
OUT=${ORIEL_EMU_OUT:-$CACHE/out/$(date +%Y%m%d-%H%M%S)}
PORT=${MOCK_PORT:-8099}
PORT2=${MOCK_PORT2:-8188}     # a second mock on another port: the target of the cross-origin redirect test (R3S-2)
EMU_PORT=${ORIEL_EMU_PORT:-5554}   # console port (even, 5554..5584); a second run alongside another emulator needs its own
SERIAL=emulator-$EMU_PORT
API=${ORIEL_EMU_API:-34}
PKG=org.oriel.client
SEED_TOKEN=SEED.access.token
SERVER=http://10.0.2.2:$PORT
export ANDROID_AVD_HOME=${ANDROID_AVD_HOME:-$CACHE/avd}
export PATH=$SDK/platform-tools:$PATH

BUILD=1; KEEP=0; REUSE=0; NEWONLY=0; ONLY=""
while [ $# -gt 0 ]; do case $1 in
    --no-build) BUILD=0;; --new-only) NEWONLY=1;; --only) ONLY=${2:?--only needs scenario numbers, e.g. 8,9}; shift;; --keep-emulator) KEEP=1;; --reuse-emulator) REUSE=1; KEEP=1;;
    --api) API=${2:?--api needs a number}; shift;; --api=*) API=${1#--api=};;
    *) echo "unknown arg $1"; exit 2;; esac; shift; done
case $API in ''|*[!0-9]*) echo "bad --api $API"; exit 2;; esac
if [ "$API" = 34 ]; then AVD=${ORIEL_EMU_AVD:-oriel_smoke}; else AVD=${ORIEL_EMU_AVD:-oriel_smoke_api$API}; fi

A() { adb -s "$SERIAL" "$@"; }
AI() { timeout 900 adb -s "$SERIAL" install "$@"; }   # an install that stalls (seen on a loaded host) must not hang the run
mkdir -p "$OUT"
LOG=$OUT/run.log
say() { echo "[$(date +%H:%M:%S)] $*" | tee -a "$LOG"; }

PASS=0; FAIL=0; RESULTS=()
check() {   # check <name> <0|1 status> [detail]
    if [ "$2" = 0 ]; then PASS=$((PASS+1)); RESULTS+=("PASS  $1"); say "PASS  $1"
    else FAIL=$((FAIL+1)); RESULTS+=("FAIL  $1  ${3:-}"); say "FAIL  $1  ${3:-}"; fi
}

MOCK_PID=; EMU_PID=
SEED_REFRESH=SEED.refresh.token
start_mock() {
    python3 "$HERE/mock_abs.py" --port "$PORT" --seed-token "$SEED_TOKEN" --seed-refresh "$SEED_REFRESH" --synth --audio-auth > "$OUT/mock.log" 2>&1 &
    MOCK_PID=$!
    for _ in $(seq 20); do curl -fs "http://127.0.0.1:$PORT/ping" >/dev/null 2>&1 && return 0; sleep 0.3; done
    say "mock server did not start"; return 1
}
stop_mock() { [ -n "$MOCK_PID" ] && kill "$MOCK_PID" 2>/dev/null; wait "$MOCK_PID" 2>/dev/null; MOCK_PID=; stop_mock2; }
MOCK2_PID=
start_mock2() {
    stop_mock2
    python3 "$HERE/mock_abs.py" --port "$PORT2" --synth > "$OUT/mock2.log" 2>&1 &
    MOCK2_PID=$!
    for _ in $(seq 20); do curl -fs "http://127.0.0.1:$PORT2/ping" >/dev/null 2>&1 && return 0; sleep 0.3; done
    say "second mock server did not start"; return 1
}
stop_mock2() { [ -n "$MOCK2_PID" ] && kill "$MOCK2_PID" 2>/dev/null; wait "$MOCK2_PID" 2>/dev/null; MOCK2_PID=; }
mockq() {   # mockq <port> <method> <path-prefix> <status regex> [authorization prefix]: how many logged requests match
    curl -fs "http://127.0.0.1:$1/__mock/log" | python3 -c "import json,re,sys;m,p,s,a=sys.argv[1:5];print(sum(1 for r in json.load(sys.stdin) if r['method']==m and r['path'].startswith(p) and re.fullmatch(s,str(r['status'])) and r['auth'].startswith(a)))" "$2" "$3" "$4" "${5:-}"
}
mockq_wait() {   # mockq_wait <timeout s> <port> <method> <path-prefix> <status regex> [authorization prefix]: until at least one matches
    local end=$((SECONDS+$1)); shift
    while [ $SECONDS -lt $end ]; do [ "$(mockq "$@" 2>/dev/null || echo 0)" -gt 0 ] && return 0; sleep 1; done; return 1
}
mockctl() { curl -fs -X POST "http://127.0.0.1:${2:-$PORT}/__mock/$1" >/dev/null; }   # mockctl <endpoint with query> [port]
mocklog() { curl -fs "http://127.0.0.1:$PORT/__mock/log"; }
mock_has() {   # mock_has <method> <path-prefix> <status>: seen since the last reset
    mocklog | python3 -c "import json,sys;m,p,s=sys.argv[1:];sys.exit(0 if any(r['method']==m and r['path'].startswith(p) and str(r['status'])==s for r in json.load(sys.stdin)) else 1)" "$1" "$2" "$3"
}

mock_wait() {  # mock_wait <timeout s> <method> <path-prefix> <status>
    local end=$((SECONDS+$1)); shift
    while [ $SECONDS -lt $end ]; do mock_has "$@" && return 0; sleep 2; done; return 1
}

cleanup() {
    say "cleanup"
    stop_mock
    if [ "$KEEP" = 0 ]; then
        A emu kill >/dev/null 2>&1
        sleep 3
        [ -n "$EMU_PID" ] && kill "$EMU_PID" 2>/dev/null
    fi
}
trap cleanup EXIT
# a stale mock from an interrupted run would make the port busy
if curl -fs "http://127.0.0.1:$PORT/ping" >/dev/null 2>&1; then echo "port $PORT busy (stale mock?); set MOCK_PORT"; exit 7; fi

# ---- helpers on the device ----
shot() { A exec-out screencap -p > "$OUT/$1.png"; echo "$OUT/$1.png"; }
shot_has() {   # shot_has <name> word... : screenshot now contains all words (OCR)
    local n=$1; shift
    local f; f=$(shot "$n"); python3 "$HERE/ocr.py" has "$f" "$@"
}
wait_text() {  # wait_text <name> <timeout s> word... : poll screenshots until all words appear; keeps the last shot
    local n=$1 t=$2; shift 2
    local end=$((SECONDS+t))
    while [ $SECONDS -lt $end ]; do
        shot_has "$n" "$@" && return 0
        sleep 2
    done
    return 1
}
tap_text() {   # tap_text <word> : OCR the screen, tap the first match
    local f xy; f=$(shot tap-tmp)
    xy=$(python3 "$HERE/ocr.py" find "$f" "$1") || return 1
    A shell input tap $xy
}
launch() { A shell monkey -p $PKG -c android.intent.category.LAUNCHER 1 >/dev/null 2>&1; }
force_stop() { A shell am force-stop $PKG; sleep 1; }
dev_cmd() {    # dev_cmd <cmd> : run a core dev command, print its ORIELDEV answer
    A logcat -c
    A shell "run-as $PKG sh -c 'cat > files/dev-cmd.tmp && mv files/dev-cmd.tmp files/dev-cmd.txt'" <<<"$1"
    sleep 4
    A logcat -d -s ORIELDEV 2>/dev/null | tail -n 5
}
core_status() { dev_cmd status | grep -o 'loggedIn=[0-9] books=[0-9]*' | tail -1; }
applog() { A shell "run-as $PKG sh -c 'cat files/logs/oriel-*.log'" 2>/dev/null; }
seed() {
    printf '{"server":"%s","user":"alice","token":"%s"}' "$SERVER" "$SEED_TOKEN" |
        A shell "run-as $PKG sh -c 'mkdir -p files; cat > files/dev-seed.json'"
}
version() { A shell dumpsys package $PKG | grep -E 'versionName|versionCode' | head -2 | tr -s ' \n' ' '; }
dismiss_dialogs() { A shell input keyevent KEYCODE_HOME >/dev/null 2>&1; }

# ---- 0. build ----
if [ "$BUILD" = 1 ] && { [ ! -f "$APKS/oriel-A.apk" ] || [ ! -f "$APKS/oriel-B.apk" ]; }; then
    say "building APKs A and B"
    "$HERE/build-apks.sh" >> "$OUT/build.log" 2>&1 || { say "build failed, see $OUT/build.log"; exit 3; }
fi
[ -f "$APKS/oriel-A.apk" ] && [ -f "$APKS/oriel-B.apk" ] || { say "missing $APKS/oriel-{A,B}.apk (run build-apks.sh)"; exit 3; }

# ---- 1. emulator ----
ensure_avd() {   # create the AVD (and install its system image) when it does not exist yet
    [ -d "$ANDROID_AVD_HOME/$AVD.avd" ] && return 0
    local img="system-images;android-$API;google_apis;x86_64" tools=$SDK/cmdline-tools/latest/bin
    [ -d "$SDK/system-images/android-$API/google_apis/x86_64" ] || { say "installing $img"; yes | "$tools/sdkmanager" --licenses >/dev/null 2>&1; "$tools/sdkmanager" "$img" >> "$OUT/sdk.log" 2>&1 || { say "sdkmanager failed, see $OUT/sdk.log"; exit 5; }; }
    mkdir -p "$ANDROID_AVD_HOME"
    say "creating AVD $AVD"
    echo no | "$tools/avdmanager" create avd -n "$AVD" -k "$img" -d pixel_5 >> "$OUT/sdk.log" 2>&1 || { say "avdmanager failed, see $OUT/sdk.log"; exit 5; }
    printf 'hw.gpu.enabled = yes\nhw.gpu.mode = swiftshader_indirect\nhw.ramSize = 3072\nhw.keyboard = yes\nshowDeviceFrame = no\ndisk.dataPartition.size = 6442450944\n' >> "$ANDROID_AVD_HOME/$AVD.avd/config.ini"
}
if adb devices | grep -q "^$SERIAL"; then
    [ "$REUSE" = 1 ] || { say "$SERIAL is already running; kill it, pass --reuse-emulator or set ORIEL_EMU_PORT"; exit 4; }
    say "reusing running $SERIAL"; A uninstall $PKG >/dev/null 2>&1
else
    [ -e /dev/kvm ] || say "WARNING: no /dev/kvm, boot will be very slow"
    ensure_avd
    say "booting AVD $AVD (headless, swiftshader_indirect, wiped data)"
    "$SDK/emulator/emulator" -avd "$AVD" -port $EMU_PORT -no-window -no-audio -no-snapshot -no-boot-anim -wipe-data \
        -gpu swiftshader_indirect > "$OUT/emulator.log" 2>&1 &
    EMU_PID=$!
    A wait-for-device
    for _ in $(seq 120); do [ "$(A shell getprop sys.boot_completed 2>/dev/null | tr -d '\r')" = 1 ] && break; sleep 3; done
fi
[ "$(A shell getprop sys.boot_completed | tr -d '\r')" = 1 ] || { say "emulator did not boot"; exit 5; }
say "booted: Android $(A shell getprop ro.build.version.release | tr -d '\r') API $(A shell getprop ro.build.version.sdk | tr -d '\r')"
A shell settings put global window_animation_scale 0; A shell settings put global transition_animation_scale 0; A shell settings put global animator_duration_scale 0
A shell input keyevent KEYCODE_WAKEUP; A shell wm dismiss-keyguard >/dev/null 2>&1
sleep 3

start_mock || exit 6
say "mock server up on :$PORT, emulator reaches it as $SERVER"
A shell "curl -s -m5 $SERVER/ping" >/dev/null 2>&1   # (the emulator image has no curl on some builds; the app is the real check)

core_pid() { A shell ps -A 2>/dev/null | tr -d '\r' | awk '$NF=="'$PKG':core"{print $2; exit}'; }
crash_lines() { A logcat -d 2>/dev/null | grep -E "FATAL EXCEPTION|NoSuchMethodError|NoSuchFieldError|NoClassDefFoundError|AbstractMethodError|IllegalAccessError|Process: $PKG|SecurityException.*org\.oriel" ; }
crash_check() {   # crash_check <label>: no crash lines in logcat since the last `logcat -c`, and the core process is still the one we saw
    local c; c=$(crash_lines | head -5)
    [ -z "$c" ]; check "S7 $1: no FATAL EXCEPTION / NoSuchMethodError in logcat" $? "$c"
    A logcat -d > "$OUT/s7-logcat-$2.txt" 2>&1
}
if [ "$NEWONLY" = 0 ]; then   # S1-S6 (skipped with --new-only)
# ---- Scenario 1: first run on build A ----
say "=== S1 first run (build A) ==="
AI -r -g "$APKS/oriel-A.apk" >> "$OUT/install.log" 2>&1; check "S1 install A" $? "$(tail -1 "$OUT/install.log")"
say "installed: $(version)"
A shell pm grant $PKG android.permission.POST_NOTIFICATIONS 2>/dev/null
launch
wait_text s1-first-run 90 "server" ; r=$?
shot s1-first-run >/dev/null
python3 "$HERE/ocr.py" text "$OUT/s1-first-run.png" > "$OUT/s1-first-run.txt"
check "S1 first run shows the sign-in page" $r "see $OUT/s1-first-run.png"

# ---- Scenario 2: sign in via seed, library loads ----
say "=== S2 seeded sign-in on build A ==="
force_stop
seed
curl -fs -X POST "http://127.0.0.1:$PORT/__mock/reset" >/dev/null
launch
wait_text s2-library-A 90 "added" ; r=$?
shot s2-library-A >/dev/null
check "S2 library titles visible (OCR)" $r "see $OUT/s2-library-A.png"
mock_has GET /api/libraries 200; check "S2 mock served /api/libraries 200" $?
mock_has GET /api/libraries/850bfee2-177f-57f1-a7aa-2a41c8bc833c/items 200; check "S2 mock served library items 200" $?
mocklog > "$OUT/s2-mock-requests.json"; applog > "$OUT/s2-app.log"
st=$(core_status); echo "$st" | grep -q 'loggedIn=1 books=[1-9]'; check "S2 core status loggedIn with books ($st)" $?

# ---- Scenario 3: update A -> B over the top ----
say "=== S3 adb install -r build B over A ==="
say "before: $(version)"
AI -r -g "$APKS/oriel-B.apk" >> "$OUT/install.log" 2>&1; check "S3 install -r B" $? "$(tail -1 "$OUT/install.log")"
say "after:  $(version)"
A shell dumpsys package $PKG | grep -q 'versionCode=201'; check "S3 versionCode is 201 after the update" $?
curl -fs -X POST "http://127.0.0.1:$PORT/__mock/reset" >/dev/null
launch
wait_text s3-after-update 90 "added" ; r=$?
shot s3-after-update >/dev/null
check "S3 still signed in and library visible after the update (OCR)" $r "see $OUT/s3-after-update.png"
shot_has s3-signin-check "Where" "server"; [ $? = 0 ] && x=1 || x=0
check "S3 no sign-in page after the update" $((x)) "sign-in page is showing: $OUT/s3-signin-check.png"
st=$(core_status); echo "$st" | grep -q 'loggedIn=1 books=[1-9]'; check "S3 core status loggedIn with books ($st)" $?
mock_wait 30 GET /api/libraries/850bfee2-177f-57f1-a7aa-2a41c8bc833c/items 200; check "S3 library fetched from the server again (200)" $?
mocklog > "$OUT/s3-mock-requests.json"
applog > "$OUT/s3-app.log"
if grep -qiE "session expired|HTTP 401|Unauthorized|signed out" "$OUT/s3-app.log"; then say "NOTE: app log mentions 401/expiry after the update, see $OUT/s3-app.log"; fi

# ---- Scenario 4: offline, cached library opens ----
say "=== S4 server offline, cached library ==="
force_stop
stop_mock
launch
wait_text s4-offline 90 "added" ; r=$?
shot s4-offline >/dev/null
check "S4 cached library opens with the server down (OCR)" $r "see $OUT/s4-offline.png"
shot_has s4-signin-check "Where" "server"; [ $? = 0 ] && x=1 || x=0
check "S4 not signed out while offline" $((x)) "$OUT/s4-signin-check.png"
applog > "$OUT/s4-app.log"
start_mock

# ---- Scenario 5: sign out, form prefills nothing sensitive ----
say "=== S5 sign out ==="
force_stop
launch
wait_text s5-home 60 "added"
tap_last() { local f xy; f=$(shot tap-tmp); xy=$(python3 "$HERE/ocr.py" findlast "$f" "$1") || return 1; A shell input tap $xy; }
shot s5-nav >/dev/null
tap_last "Settings"; sleep 2
shot s5-settings >/dev/null
tap_last "Out"; sleep 2          # the "Sign Out" row opens the confirm sheet
shot s5-signout-dialog >/dev/null
A shell input tap 540 1975; sleep 2   # the sheet's blue Sign Out button (white-on-blue text defeats OCR; fixed AVD 1080x2340)
if wait_text s5-after-signout 30 "Where" "server"; then
    python3 "$HERE/ocr.py" text "$OUT/s5-after-signout.png" > "$OUT/s5-signin-form.txt"
    check "S5 sign-in form shown after sign out" 0
    # the form must not prefill the password or a token; the screenshot text must not hold them either
    if grep -qiE "smoke-password|SEED\.access" "$OUT/s5-signin-form.txt"; then check "S5 form shows no password or token" 1 "$OUT/s5-after-signout.png"; else check "S5 form shows no password or token" 0; fi
    if grep -qi "10.0.2.2" "$OUT/s5-signin-form.txt"; then say "NOTE: server address is prefilled after sign out (not sensitive): see $OUT/s5-after-signout.png"; fi
    if A shell "run-as $PKG sh -c 'cat files/*.ini shared_prefs/* 2>/dev/null'" | grep -qiE "smoke-password|SEED\.access"; then check "S5 no token or password left in app files after sign out" 1; else check "S5 no token or password left in app files after sign out" 0; fi
    force_stop; launch
    if wait_text s5-restart 60 "Where" "server"; then check "S5 stays signed out after a restart" 0; else check "S5 stays signed out after a restart" 1 "$OUT/s5-restart.png"; fi
else
    check "S5 sign out reached the sign-in form" 1 "navigation by OCR failed; see $OUT/s5-*.png"
fi

# ---- Scenario 6: real typed sign-in (refresh token), access token expires, update A -> B ----
say "=== S6 typed login on A, access token expired, update to B (refresh path) ==="
force_stop
AI -r -d -g "$APKS/oriel-A.apk" >> "$OUT/install.log" 2>&1
A shell dumpsys package $PKG | grep -q 'versionCode=200'; check "S6 back on build A (versionCode 200)" $?
curl -fs -X POST "http://127.0.0.1:$PORT/__mock/reset" >/dev/null
launch
A shell settings put secure show_ime_with_hard_keyboard 0    # no soft keyboard: it races with `input text` and drops characters
# The phone sign-in is three steps (OnboardingPage): 1 address + Continue (Enter on the field is Go), 2 "Connected" + Continue, 3 user + password.
# NOT YET RUN on an emulator (written with the phase 2 sign-in rework): positions come from OCR (tap_last), not fixed coordinates.
typed=1
for attempt in 1 2 3; do
    wait_text s6-form 60 "Where" "server" || break
    A shell input tap 540 640;  sleep 1
    A shell input keyevent KEYCODE_MOVE_END $(printf 'KEYCODE_DEL %.0s' $(seq 60)); sleep 1   # the address is prefilled after a sign-out
    A shell input text "$SERVER"; sleep 1
    A shell input keyevent KEYCODE_ENTER; sleep 3                   # Go: Oriel asks the address what it is
    wait_text s6-step2 30 "Connected" "Audiobookshelf" || { say "step 2 did not show (attempt $attempt)"; force_stop; launch; continue; }
    tap_last "Continue"; sleep 2
    wait_text s6-step3 20 "Sign" "Username" || { say "step 3 did not show (attempt $attempt)"; force_stop; launch; continue; }
    sleep 2                                                         # the first empty field takes the focus by itself
    A shell input text alice; sleep 1
    A shell input keyevent KEYCODE_TAB; sleep 1; A shell input text smoke-password; sleep 1
    shot s6-form-filled >/dev/null
    if python3 "$HERE/ocr.py" has "$OUT/s6-form-filled.png" alice; then typed=0; break; fi
    say "typing went wrong (attempt $attempt), restarting the form"; force_stop; launch
done
if [ $typed = 0 ]; then
    A shell input keyevent KEYCODE_ENTER; sleep 3
    shot_has s6-submit-chk "Where" "server" "Sign" && tap_last "Sign in"      # Enter did not submit: tap the button
    wait_text s6-library-A 60 "added"; check "S6 typed sign-in (three steps) loads the library on A (OCR)" $? "$OUT/s6-library-A.png"
    mock_has GET /ping 200; check "S6 mock saw the address check GET /ping 200" $?
    mock_has POST /login 200; check "S6 mock saw POST /login 200" $?
else
    check "S6 could type into the sign-in form" 1 "$OUT/s6-form-filled.png"
fi
sleep 3
curl -fs -X POST "http://127.0.0.1:$PORT/__mock/expire" >/dev/null     # every access token is now dead, the refresh token still works
curl -fs -X POST "http://127.0.0.1:$PORT/__mock/reset-log" >/dev/null 2>&1
AI -r -g "$APKS/oriel-B.apk" >> "$OUT/install.log" 2>&1; check "S6 install -r B" $? "$(tail -1 "$OUT/install.log")"
launch
wait_text s6-after-update 90 "added"; r=$?
shot s6-after-update >/dev/null
check "S6 signed in after update with an expired access token (OCR)" $r "$OUT/s6-after-update.png"
shot_has s6-signin-check "Where" "server"; [ $? = 0 ] && x=1 || x=0
check "S6 no sign-in page after update" $((x)) "$OUT/s6-signin-check.png"
mock_wait 30 POST /auth/refresh 200; check "S6 app refreshed the session (POST /auth/refresh 200)" $?
mock_wait 30 GET /api/libraries/850bfee2-177f-57f1-a7aa-2a41c8bc833c/items 200; check "S6 library fetched after refresh (200)" $?
mocklog > "$OUT/s6-mock-requests.json"; applog > "$OUT/s6-app.log"

# ---- Scenario 7: R2-6 playback and download services on this API level (guards for calls newer than minSdk 28) ----
say "=== S7 services on API $(A shell getprop ro.build.version.sdk | tr -d '\r'): playback service, media button, download ==="
A uninstall $PKG >/dev/null 2>&1; AI -r -g "$APKS/oriel-B.apk" >> "$OUT/install.log" 2>&1; A shell pm grant $PKG android.permission.POST_NOTIFICATIONS 2>/dev/null
seed; curl -fs -X POST "http://127.0.0.1:$PORT/__mock/reset" >/dev/null   # S7 starts from a known signed-in state, whatever S6 left behind
launch
wait_text s7-library 90 "added"; check "S7 signed in with the library showing (seeded)" $? "$OUT/s7-library.png"
st=$(core_status); echo "$st" | grep -q 'loggedIn=1 books=[1-9]'; check "S7 core status loggedIn with books ($st)" $?
fg_ok() { applog | grep -c "OrielService.*startForeground ok"; }
FG0=$(fg_ok)
P0=$(core_pid); say "core process pid before: ${P0:-none}"
[ -n "$P0" ]; check "S7 core process (:core) is running before the checks" $?
A logcat -c
A shell am start-foreground-service -n $PKG/org.oriel.PlaybackService > "$OUT/s7-start-fgs.txt" 2>&1
sleep 8
! grep -qiE "error|exception|not found" "$OUT/s7-start-fgs.txt"; check "S7 am start-foreground-service PlaybackService accepted" $? "$(cat "$OUT/s7-start-fgs.txt")"
crash_check "PlaybackService start" fgs
applog > "$OUT/s7-app.log"
[ "$(fg_ok)" -gt "$FG0" ]; check "S7 PlaybackService reached startForeground (new 'startForeground ok' in the app log)" $? "$(grep -i 'OrielService' "$OUT/s7-app.log" | tail -3)"
A shell dumpsys activity services $PKG | grep -q "PlaybackService"; check "S7 PlaybackService is a running service" $?
P1=$(core_pid); [ -n "$P1" ] && [ "$P1" = "$P0" ]; check "S7 core process survived the service start (pid $P0 -> ${P1:-gone})" $?
A logcat -c
A shell input keyevent KEYCODE_MEDIA_PLAY_PAUSE; sleep 6
crash_check "media button" key
P2=$(core_pid); [ -n "$P2" ] && [ "$P2" = "$P0" ]; check "S7 core process survived KEYCODE_MEDIA_PLAY_PAUSE (pid ${P2:-gone})" $?
applog > "$OUT/s7-app.log"
st=$(core_status); echo "$st" | grep -q 'loggedIn=1'; check "S7 core still answers dev-cmd status after the media button ($st)" $?
# a download: any library book id; the mock serves no audio, so the download fails or waits, but DownloadService must start and not crash
BOOK=$(dev_cmd "books 100000" | grep -o 'book [^ ]*' | head -1 | cut -d' ' -f2)
say "download test book: ${BOOK:-none}"
if [ -n "$BOOK" ]; then
    mockctl "file-delay?ms=700"
    A logcat -c
    dev_cmd "dl $BOOK" | tee "$OUT/s7-dl-cmd.txt" >/dev/null
    # the service lives only while books are queued: poll for it (a small mock file can finish within seconds)
    dls=1; end=$((SECONDS+25))
    while [ $SECONDS -lt $end ]; do
        A shell dumpsys activity services $PKG > "$OUT/s7-services.txt" 2>&1
        grep -q "org.oriel.DownloadService" "$OUT/s7-services.txt" && { dls=0; break; }
        sleep 0.4
    done
    sleep 4
    crash_check "download" dl
    check "S7 DownloadService was started (seen in dumpsys activity services)" $dls "see $OUT/s7-services.txt and s7-dlstatus.txt"
    P3=$(core_pid); [ -n "$P3" ] && [ "$P3" = "$P0" ]; check "S7 core process survived the download start (pid ${P3:-gone})" $?
    dev_cmd dlstatus > "$OUT/s7-dlstatus.txt"
    mockctl "file-delay?ms=0"
    A shell dumpsys notification --noredact 2>/dev/null | grep -c "org.oriel" > "$OUT/s7-notif-count.txt"
else
    check "S7 found a library book to download" 1 "dev-cmd books returned nothing"
fi

fi   # NEWONLY (S1-S7)

# ---- Scenarios 8-11: round 3 Java/JNI changes on this API level (R3P-1/2/8/9/13/17/21, R3S-2/15) ----
has() { local t; t=$(cat); grep -qE -- "$1" <<<"$t"; }   # has <regex>: stdin contains it. Reads all of stdin first: grep -q under pipefail would SIGPIPE the producer
want() { [ -z "$ONLY" ] || [[ ",$ONLY," == *",$1,"* ]]; }
cmd_put() {   # cmd_put <text>: hand one command to the core and wait until it has been read. The core polls once a second and deletes the
              # file when it reads it, so a second write before that would silently replace the first.
    A shell "run-as $PKG sh -c 'cat > files/dev-cmd.tmp && mv files/dev-cmd.tmp files/dev-cmd.txt'" <<<"$1"
    local end=$((SECONDS+90))
    while [ $SECONDS -lt $end ]; do
        A shell "run-as $PKG sh -c 'ls files/dev-cmd.txt 2>/dev/null'" | has dev-cmd || return 0
        sleep 0.25
    done
    return 1
}
dcs() {        # dcs <cmd> [extra wait s]: run a dev command and print the ORIELDEV answer lines
    local before; before=$(A logcat -d -s ORIELDEV 2>/dev/null | wc -l)
    cmd_put "$1"
    sleep "${2:-0.8}"
    A logcat -d -s ORIELDEV 2>/dev/null | tail -n +$((before+1)) | grep -v '^---'
}
stfield() { sed -n "s/.*[ ]$1=\\([^ ]*\\).*/\\1/p" | tail -1; }   # stfield <key>: one field of a `status` line on stdin
status_line() { dcs status 0.8 | grep ' status ' | tail -1; }
wait_status() {   # wait_status <timeout s> <awk-ish bash test on $L>: poll `status` until the expression holds; the last line stays in $L
    local end=$((SECONDS+$1)) expr=$2
    while [ $SECONDS -lt $end ]; do L=$(status_line); eval "$expr" && return 0; sleep 1; done
    return 1
}
svc_running() { A shell dumpsys activity services $PKG 2>/dev/null | has "ServiceRecord.*$1"; }
svc_foreground() { A shell dumpsys activity services $PKG 2>/dev/null | awk -v c="$1" '/ServiceRecord/ {on = index($0, c)} on && /isForeground=true/ {f=1} END {exit !f}'; }
notif_channel() { A shell dumpsys notification --noredact 2>/dev/null | grep "NotificationRecord" | has "pkg=$PKG.*channel=$1"; }
logmark() { LOGMARK=$(applog | wc -l); }
logsince() { applog | tail -n +$((LOGMARK+1)); }
core_up() {   # core_up <timeout s>: the :core process answers dev-cmd status with the signed-in library
    local end=$((SECONDS+$1)) l
    while [ $SECONDS -lt $end ]; do l=$(status_line); echo "$l" | has 'loggedIn=1 books=[1-9]' && return 0; sleep 2; done; return 1
}
seed_refresh() {
    printf '{"server":"%s","user":"alice","token":"%s","refresh":"%s"}' "$SERVER" "$SEED_TOKEN" "$SEED_REFRESH" |
        A shell "run-as $PKG sh -c 'mkdir -p files; cat > files/dev-seed.json'"
}
fresh_install() {   # fresh_install: build B, signed in with an access and a refresh token, library loaded, mock reset
    force_stop; A uninstall $PKG >/dev/null 2>&1; A logcat -c
    AI -r -g "$APKS/oriel-B.apk" >> "$OUT/install.log" 2>&1
    A shell pm grant $PKG android.permission.POST_NOTIFICATIONS 2>/dev/null
    mockctl reset; mockctl "audio-mode?mode=direct"; mockctl "file-delay?ms=0"
    seed_refresh; launch
    core_up 120
}
BOOK1=f913272c-13aa-5ab7-94d1-9a20f1c60520    # library items of the fixture library; every book answers with the 3-file play session
BOOK2=3e627d3f-9eb9-526b-8a6b-7654fce1a5be
BOOK3=0937ba65-c699-5959-81ab-c2d7e88f0000
PLAYLOG='OrielPlayer|OrielService|OrielNative|OrielSession|OrielDownloads'

if want 8; then
say "=== S8 playback: deferred play, token rotation, redirects, source generation (R3P-1/2/21, R3S-2) ==="
A logcat -c
fresh_install; check "S8 signed in with the library (seeded access + refresh token)" $? "$(status_line)"
start_mock2
# R3P-8/13 baseline: the core has started, pushed volume/rate/unplug settings and nothing is parked: no service, no notification
sleep 5
logmark
! svc_running PlaybackService; check "S8 no PlaybackService after a core start with nothing playing (R3P-8/13)" $?
! notif_channel oriel_playback; check "S8 no playback notification after a core start (R3P-8/13)" $?

# R3P-1: a load that plays (the car path loadBook(id, true)): the source is handed to the player first, then play, never play on an empty player
logmark
dcs "play $BOOK2" 0.3 >/dev/null
wait_status 90 '[[ $(echo "$L" | stfield playing) = 1 && $(echo "$L" | stfield pos | cut -d. -f1) -ge 4200 ]]'; check "S8 load+play: playing from the saved position (R3P-1)" $? "$L"
logsince > "$OUT/s8-play.log"
grep -E "$PLAYLOG" "$OUT/s8-play.log" > "$OUT/s8-play-player.log"
grep -q "play requested by the core: state=[A-Z]* items=1" "$OUT/s8-play.log"; check "S8 play arrived after the source was in the player (items=1, R3P-1)" $? "$(grep 'play requested' "$OUT/s8-play.log" | head -2)"
! grep -qE "play on an empty player|play with no source" "$OUT/s8-play.log"; check "S8 no 'play on an empty player' fallback (R3P-1)" $?
svc_running PlaybackService; check "S8 first Play starts the PlaybackService (R3P-8)" $?
grep -q "starting the playback service for a queued command" "$OUT/s8-play.log"; check "S8 service was started by the queued Play, log line present (R3P-8)" $?
notif_channel oriel_playback; check "S8 playback notification is up while playing" $?
A shell dumpsys media_session 2>/dev/null | has "state=PlaybackState \{state=(PLAYING\(3\)|3),"; check "S8 media session reports PLAYING (dumpsys media_session)" $?

# R3P-21(6): the end of a file arrives tagged with the current generation and moves on to the next file (a stale-tag mix-up would stall here)
dcs "seek 6593" 0.3 >/dev/null
wait_status 60 '[[ $(echo "$L" | stfield pos | cut -d. -f1) -ge 6601 && $(echo "$L" | stfield playing) = 1 ]]'; check "S8 end of file 2 hands over to file 3 and keeps playing (R3P-21 generation tag)" $? "$L"
echo "$L" | has 'err= *$'; check "S8 no player error across the file change" $? "$L"

# R3P-2: the access token expires and is refreshed; the next range request of the SAME stream (a seek) must carry the new token
mockctl reset-log
mockctl expire
dcs "seek 4400" 0.3 >/dev/null
mockq_wait 60 $PORT GET /public/session/ '2[0-9][0-9]' 'acc-'; check "S8 after a refresh the player's next range request carries the new token (R3P-2)" $? "$(mocklog | python3 -c "import json,sys;[print(r['method'],r['path'],r['status'],r['auth']) for r in json.load(sys.stdin) if 'public' in r['path']]" | tr '\n' ';')"
mock_has POST /auth/refresh 200; check "S8 the expired token was refreshed (POST /auth/refresh 200)" $?
[ "$(mockq $PORT GET /public/session/ '2[0-9][0-9]' 'SEED')" = 0 ]; check "S8 no stream request was served with the expired token" $?
wait_status 30 '[[ $(echo "$L" | stfield playing) = 1 && $(echo "$L" | stfield pos | cut -d. -f1) -ge 4400 ]]'; check "S8 still playing after the token rotation" $? "$L"
echo "$L" | has 'err= *$'; check "S8 no player error after the token rotation" $? "$L"
mocklog > "$OUT/s8-token-rotation-mock.json"

# R3S-2: a redirect inside the origin is followed (and keeps the credentials); one to another origin (same host, other port) is refused and
# the other server sees nothing at all, in particular no Authorization header
mockctl reset-log
mockctl "audio-mode?mode=redirect-same"
dcs "seek 5300" 0.3 >/dev/null
mockq_wait 40 $PORT GET /__audio/ '2[0-9][0-9]' 'acc-'; check "S8 same-origin redirect followed, credentials kept on the hop (R3S-2)" $? "$(mocklog | tr -d '\n' | cut -c1-300)"
wait_status 30 '[[ $(echo "$L" | stfield playing) = 1 ]]'; check "S8 playing through a same-origin redirect" $? "$L"
mockctl reset-log; mockctl reset-log "$PORT2"
mockctl "audio-mode?mode=redirect-cross&target=http://10.0.2.2:$PORT2"
dcs "seek 4100" 0.3 >/dev/null
wait_status 45 'echo "$L" | has "redirect to another origin refused"'; check "S8 cross-origin redirect refused by the player (R3S-2)" $? "$L"
n2=$(curl -fs "http://127.0.0.1:$PORT2/__mock/log" | python3 -c "import json,sys;print(sum(1 for r in json.load(sys.stdin) if r['path'] != '/ping'))")
[ "$n2" = 0 ]; check "S8 the second origin received no request at all, so no Authorization header ($n2 requests)" $? "$(curl -fs "http://127.0.0.1:$PORT2/__mock/log")"
mocklog > "$OUT/s8-redirect-mock.json"; curl -fs "http://127.0.0.1:$PORT2/__mock/log" > "$OUT/s8-redirect-mock2.json"
mockctl "audio-mode?mode=direct"
dcs "play $BOOK2" 0.3 >/dev/null
wait_status 60 '[[ $(echo "$L" | stfield playing) = 1 ]]'; check "S8 plays again once the redirect is gone (no wedged state)" $? "$L"

# R3P-13: a setting changes the running player and starts nothing otherwise
dcs "rate 1.5" 0.3 >/dev/null; sleep 2
A shell dumpsys media_session 2>/dev/null | has "speed=1.5"; check "S8 setRate reaches the running player (media session speed=1.5, R3P-13)" $?
dcs "rate 1" 0.3 >/dev/null
dcs pause 0.3 >/dev/null
fi

if want 9; then
say "=== S9 parked book and cold starts: no service, first Play starts it, replayed Play, ready-gated load (R3P-8/9/13) ==="
need_book=0
if ! want 8; then fresh_install; start_mock2; dcs "play $BOOK2" 0.3 >/dev/null; wait_status 90 '[[ $(echo "$L" | stfield playing) = 1 ]]' || need_book=1; dcs pause 0.3 >/dev/null; fi
check "S9 a book is parked to start with" $need_book "$(status_line)"
force_stop
launch
core_up 120; check "S9 core is back after a force-stop" $? "$(status_line)"
logmark
sleep 20   # the core parks the last book, pushes volume, rate and the unplug setting: none of it may start a service
L=$(status_line)
echo "$L" | has 'hasBook=1'; check "S9 the last book is parked after the restart" $? "$L"
! svc_running PlaybackService; check "S9 parked book: no PlaybackService (R3P-8)" $? "$(A shell dumpsys activity services $PKG | grep ServiceRecord | tr '\n' ' ')"
! notif_channel oriel_playback; check "S9 parked book: no playback notification (R3P-8)" $?
! logsince | has "starting the playback service"; check "S9 nothing asked for the service while parked (R3P-8/13)" $? "$(logsince | grep 'starting the playback' | head -2)"
# the first Play starts it: the remembered source and position are restored, the settings (rate) are applied by create()
dcs resume 0.3 >/dev/null
wait_status 60 '[[ $(echo "$L" | stfield playing) = 1 ]]'; check "S9 the first Play after a parked start plays (R3P-8)" $? "$L"
svc_running PlaybackService; check "S9 ...and started the PlaybackService" $?
logsince | has "restoring the source \(service created\)"; check "S9 the service restored the remembered source at creation (log)" $?
dcs pause 0.3 >/dev/null

# R3P-9: a Play that arrives before the core is ready is kept and replayed once the media session listens; a Pause cancels it
dcs "pendplay" 0.3 >/dev/null
wait_status 40 '[[ $(echo "$L" | stfield playing) = 1 ]]'; check "S9 a Play kept while the core was not ready is replayed and plays (R3P-9)" $? "$L"
logsince | has "core not ready, command 0 kept"; check "S9 log shows the Play was kept ('core not ready, command 0 kept')" $?
dcs pause 0.3 >/dev/null; sleep 3
logmark
dcs "pendplay cancel" 0.3 >/dev/null
sleep 10
L=$(status_line)
echo "$L" | has 'playing=0'; check "S9 a Pause that follows the kept Play cancels it (R3P-9, R2-17b)" $? "$L"

# R3P-9: a load requested while the core is still signing in waits for the session (no request without a token)
dcs pause 0.3 >/dev/null
force_stop
mockctl reset-log
# the way a car starts it: the exported PlaybackService boots the core with no UI (a UI start would load the last book itself and
# replace the request, as the user opening the app would)
A shell am start-foreground-service -n $PKG/org.oriel.PlaybackService >/dev/null 2>&1
for _ in $(seq 100); do A shell "run-as $PKG sh -c 'ls files/logs/ 2>/dev/null'" | has log && break; sleep 0.1; done
cmd_put "play $BOOK3"
wait_status 120 '[[ $(echo "$L" | stfield playing) = 1 && "$(echo "$L" | stfield book)" = "'$BOOK3'" ]]'; check "S9 a play issued at process start waits for the session and then plays that book (R3P-9)" $? "$L"
mocklog > "$OUT/s9-cold-play-mock.json"; applog > "$OUT/s9-cold-play-app.log"
mockq_wait 5 $PORT POST "/api/items/$BOOK3/play" 200; check "S9 the server saw the play request answered 200 (it carried a valid token)" $? "$(mocklog | tr -d '\n' | cut -c1-300)"
[ "$(mockq $PORT POST /api/items/ '401')" = 0 ]; check "S9 no 401 on the play request (not sent before the token was loaded)" $?
dcs pause 0.3 >/dev/null
force_stop; launch; core_up 120   # the next scenarios want the UI process (it hosts the core's lifetime) back
fi

if want 10; then
say "=== S10 DownloadService: foreground, wake lock, expired token on the plan (R3P-17, R3P-2) ==="
if ! want 8 && ! want 9; then fresh_install; start_mock2; fi
dcs "dlwifi off" 0.3 >/dev/null
mockctl "file-delay?ms=0"
mockctl expire     # the access token is dead; the plan request must refresh once and go on instead of failing the book
dcs "dl $BOOK1" 0.3 >/dev/null
end=$((SECONDS+60)); done_ok=1
while [ $SECONDS -lt $end ]; do
    dcs dlstatus 0.8 | has "dl $BOOK1 .*state=3 " && { done_ok=0; break; }
    sleep 2
done
check "S10 a download started with an expired token finishes (plan refreshed once, R3P-2)" $done_ok "$(dcs dlstatus 0.8 | grep " dl " | tail -1)"
mock_has POST /auth/refresh 200; check "S10 the plan 401 caused a refresh" $?
dcs "dlremove $BOOK1" 0.3 >/dev/null
# R3P-17: a slow download: the foreground service, its type, the wake lock and the progress notification while it runs, all gone after
mockctl "file-delay?ms=1000"
dcs "dl $BOOK3" 0.3 >/dev/null
fg=1; wl=1; nf=1
end=$((SECONDS+40))
while [ $SECONDS -lt $end ]; do
    svc_foreground org.oriel.DownloadService && fg=0
    A shell dumpsys power 2>/dev/null | has '^\s+PARTIAL_WAKE_LOCK\s+.oriel:downloads' && wl=0
    notif_channel downloads && nf=0
    [ $fg = 0 ] && [ $wl = 0 ] && [ $nf = 0 ] && break
    sleep 1
done
check "S10 DownloadService runs in the foreground while a book downloads (R3P-17)" $fg "$(A shell dumpsys activity services $PKG | grep -A2 DownloadService | head -3)"
if [ "$API" -ge 29 ]; then A shell dumpsys activity services $PKG | grep -A40 "ServiceRecord.*DownloadService" | has "types=0x?0*1( |$)"; check "S10 foreground service type is dataSync (types=1)" $?; fi
check "S10 partial wake lock oriel:downloads held while downloading (dumpsys power, R3P-17)" $wl "$(A shell dumpsys power | grep -i 'oriel:downloads' | head -2)"
check "S10 progress notification (channel downloads) is showing" $nf
dcs dlstatus 0.8 | grep "downloads count" | has 'active=1'; check "S10 the core reports one active download" $?
end=$((SECONDS+150)); fin=1
while [ $SECONDS -lt $end ]; do
    dcs dlstatus 0.8 | has "dl $BOOK3 .*state=3 " && { fin=0; break; }
    sleep 3
done
check "S10 the slow download finishes" $fin "$(dcs dlstatus 0.8 | grep ' dl ' | tail -1)"
sleep 6
! svc_running DownloadService; check "S10 DownloadService stops when the queue is empty (R3P-17)" $?
[ -z "$(A shell dumpsys power 2>/dev/null | grep -E '^\s+PARTIAL_WAKE_LOCK\s+.oriel:downloads')" ]; check "S10 the wake lock is released when it stops (R3P-17)" $?
notif_channel download_results; check "S10 a result notification (channel download_results) is left" $?
mockctl "file-delay?ms=0"
fi

if want 11; then
say "=== S11 AccessPolicy package trust on the device (R3S-15) ==="
if ! want 8 && ! want 9 && ! want 10; then fresh_install; fi
STUBS=$OUT/stubs; mkdir -p "$STUBS"
# an allow-listed name that the image does not already own (the Auto stub is a system app on the Google images and cannot be replaced)
STUBPKG=
for c in com.google.android.carassistant com.google.android.apps.automotive.templates.host com.google.android.projection.gearhead; do
    A shell pm list packages "$c" | tr -d '\r' | has "^package:$c\$" || { STUBPKG=$c; break; }
done
if [ -n "$STUBPKG" ]; then
    STUBCERT=$("$HERE/stub-apk.sh" "$STUBPKG" "$STUBS/stub.apk" 2>>"$OUT/stub.log" | tail -1)
    [ -f "$STUBS/stub.apk" ]; check "S11 built a stub APK named $STUBPKG, signed with a throw-away key" $? "$(tail -2 "$OUT/stub.log")"
    AI -r "$STUBS/stub.apk" >> "$OUT/install.log" 2>&1; check "S11 installed the sideloaded stub $STUBPKG" $? "$(tail -1 "$OUT/install.log")"
    A shell dumpsys package "$STUBPKG" | has "flags=\[ SYSTEM" && x=1 || x=0
    check "S11 the stub is not a system app" $x
else
    say "NOTE: every allow-listed Auto package is preinstalled on this image, the sideloaded-name check is skipped"
fi
pv() { dcs "pkgverify $1" 0.8 | grep "pkgverify $1" | tail -1; }
if [ -n "$STUBPKG" ]; then r=$(pv "$STUBPKG"); echo "$r" | has "= refused"; check "S11 a sideloaded app under an allow-listed name is refused (R3S-15; its cert $STUBCERT)" $? "$r"; fi
# the Google and system packages preinstalled on this image: system apps on the allow-list, found through the manifest's <queries> (Android 11+)
for p in com.google.android.projection.gearhead com.google.android.googlequicksearchbox com.android.systemui com.android.bluetooth android; do
    if A shell pm list packages "$p" | tr -d '\r' | has "^package:$p\$"; then
        r=$(pv $p); echo "$r" | has "= allowed"; check "S11 system app $p on the allow-list is accepted (R3S-15)" $? "$r"
    else say "NOTE: $p is not installed on this image, skipped"; fi
done
r=$(pv com.google.android.gms); echo "$r" | has "= refused"; check "S11 a system app that is not on the allow-list is refused" $? "$r"
r=$(pv org.oriel.nothing); echo "$r" | has "= refused"; check "S11 an unknown package is refused, no crash" $? "$r"
crash_lines | head -3 | grep -q .; [ $? = 0 ] && x=1 || x=0; check "S11 no crash while checking packages" $x "$(crash_lines | head -3)"
[ -n "$STUBPKG" ] && A uninstall "$STUBPKG" >/dev/null 2>&1
fi

if want 8 || want 9 || want 10 || want 11; then
    A logcat -d > "$OUT/s8-11-logcat.txt" 2>&1
    crash_lines | head -5 | grep -q .; [ $? = 0 ] && x=1 || x=0; check "S8-11 no FATAL EXCEPTION / NoSuchMethodError in logcat" $x "$(crash_lines | head -5)"
    applog > "$OUT/s8-11-app.log"
fi

# ---- Scenario 12: ebook-only book in the reader, also with an expired access token (the UI process cannot refresh it itself) ----
if want 12; then
say "=== S12 ebook reader (R3-ebook: 401 on the UI process's own request must renew and retry, not show an error) ==="
A uninstall $PKG >/dev/null 2>&1; AI -r -g "$APKS/oriel-B.apk" >> "$OUT/install.log" 2>&1; check "S12 install B" $? "$(tail -1 "$OUT/install.log")"
A shell pm grant $PKG android.permission.POST_NOTIFICATIONS 2>/dev/null
printf '{"server":"%s","user":"alice","token":"%s","refresh":"%s"}' "$SERVER" "$SEED_TOKEN" "$SEED_REFRESH" |   # with a refresh token: the core can renew
    A shell "run-as $PKG sh -c 'mkdir -p files; cat > files/dev-seed.json'"
mockctl reset; mockctl "ebooks?on=1"
launch
wait_text s12-library 90 "Cookbook"; check "S12 the library lists the ebook-only book (OCR)" $? "see $OUT/s12-library.png"
open_cookbook() { tap_text Cookbook; sleep 4; A shell input tap 540 1283; }   # the book sheet's Read button (1080x2340 screen)
mockctl reset-log
open_cookbook
mock_wait 40 GET /api/items/eb-cookbook-0001/ebook 200; check "S12 the mock served the ebook file (200)" $?
wait_text s12-reader 40 "Page" "of"; r=$?
check "S12 the reader shows the book" $r "see $OUT/s12-reader.png"
shot_has s12-reader-err "Cannot" "download" && x=1 || x=0; check "S12 no download error on screen" $x
A shell input keyevent KEYCODE_BACK; sleep 2; A shell input keyevent KEYCODE_BACK; sleep 2
# (the reader keeps the book it has open and would not ask the server again: the second visit is the audio+ebook pair, whose
# Read button is the second one on its sheet)
mockctl expire; mockctl reset-log
tap_text Paired; sleep 4; A shell input tap 540 1468
# (whether the UI's first request meets the stale token is a race with the core's own refresh, so the 401 is only noted; the unit test
# ebookOpenSurvivesAnExpiredAccessToken pins that path)
mock_wait 40 POST /auth/refresh 200; check "S12 the core renewed the session (POST /auth/refresh)" $?
mock_wait 40 GET /api/items/eb-paired-0001/ebook 200; check "S12 the ebook was served to the renewed token (200)" $?
mock_has GET /api/items/eb-paired-0001/ebook 401 && say "S12 note: the UI's first request did meet the stale token (401) and retried" || say "S12 note: the core renewed the token before the UI asked"
wait_text s12-reader-renewed 40 "Page" "of"; r=$?
check "S12 the reader shows the book after the token expired, without a Retry" $r "see $OUT/s12-reader-renewed.png"
shot_has s12-reader-renewed-err "Cannot" "download" && x=1 || x=0; check "S12 no download error after the renewal" $x
mocklog > "$OUT/s12-mock-requests.json"
mockctl "ebooks?on=0"
fi

# ---- Scenario 13: the server marker (docs/sync.md "The server marker"): another device moved the playing book ----
if want 13; then
say "=== S13 server marker: the playing book, the server holds a later position (pull) ==="
fresh_install; check "S13 signed in with the library" $? "$(status_line)"
dcs "play $BOOK2" 0.3 >/dev/null
wait_status 90 '[[ $(echo "$L" | stfield playing) = 1 && $(echo "$L" | stfield pos | cut -d. -f1) -ge 4200 ]]'; check "S13 playing Frankenstein from the saved position" $? "$L"
echo "$L" | has 'serverPos=-1.0'; check "S13 no marker while the server holds what we hold" $? "$L"
POS=$(echo "$L" | stfield pos | cut -d. -f1); TARGET=$((POS + 3000))
# the Now Playing sheet is opened for the pixel check
tap_text Fixture; sleep 3; shot s13-nowplaying-before >/dev/null   # the mini player (the play-session fixture names the book "The Fixture Book")
rearm() { mockctl "progress?id=$BOOK2&sec=$TARGET"; dcs catchup 0.5 >/dev/null; }   # the other device is at TARGET; our pull learns it
rearm
wait_status 20 '[[ $(echo "$L" | stfield serverPos | cut -d. -f1) -ge $((TARGET-2)) ]]'; check "S13 after the pull the core exposes the server's position (serverPos≈$TARGET)" $? "$L"
echo "$L" | has 'playing=1'; check "S13 the listener was not moved (still playing)" $? "$L"
sleep 1; f=$(shot s13-marker); xy=$(python3 "$HERE/flag.py" "$f"); check "S13 the amber flag is on the progress bar (screenshot)" $? "see $f ($xy)"
if [ -n "$xy" ]; then
    rearm; set -- $xy; A shell input tap "$1" "$2"
    wait_status 20 '[[ $(echo "$L" | stfield pos | cut -d. -f1) -ge $((TARGET-30)) ]]'; check "S13 tapping the flag seeks to the server's position (pos≈$TARGET)" $? "$L"
    wait_status 20 '[[ $(echo "$L" | stfield serverPos | cut -d. -f1) = -1 ]]'; check "S13 the flag is gone once we are there" $? "$L"
fi
shot s13-after >/dev/null
mockctl progress
fi

# ---- summary ----
say "=== SUMMARY ($PASS passed, $FAIL failed) ==="
printf '%s\n' "${RESULTS[@]}" | tee "$OUT/summary.txt"
say "output: $OUT"
[ "$FAIL" = 0 ]
