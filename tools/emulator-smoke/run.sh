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
EMU_PORT=${ORIEL_EMU_PORT:-5554}   # console port (even, 5554..5584); a second run alongside another emulator needs its own
SERIAL=emulator-$EMU_PORT
API=${ORIEL_EMU_API:-34}
PKG=org.oriel.client
SEED_TOKEN=SEED.access.token
SERVER=http://10.0.2.2:$PORT
export ANDROID_AVD_HOME=${ANDROID_AVD_HOME:-$CACHE/avd}
export PATH=$SDK/platform-tools:$PATH

BUILD=1; KEEP=0; REUSE=0
while [ $# -gt 0 ]; do case $1 in
    --no-build) BUILD=0;; --keep-emulator) KEEP=1;; --reuse-emulator) REUSE=1; KEEP=1;;
    --api) API=${2:?--api needs a number}; shift;; --api=*) API=${1#--api=};;
    *) echo "unknown arg $1"; exit 2;; esac; shift; done
case $API in ''|*[!0-9]*) echo "bad --api $API"; exit 2;; esac
if [ "$API" = 34 ]; then AVD=${ORIEL_EMU_AVD:-oriel_smoke}; else AVD=${ORIEL_EMU_AVD:-oriel_smoke_api$API}; fi

A() { adb -s "$SERIAL" "$@"; }
mkdir -p "$OUT"
LOG=$OUT/run.log
say() { echo "[$(date +%H:%M:%S)] $*" | tee -a "$LOG"; }

PASS=0; FAIL=0; RESULTS=()
check() {   # check <name> <0|1 status> [detail]
    if [ "$2" = 0 ]; then PASS=$((PASS+1)); RESULTS+=("PASS  $1"); say "PASS  $1"
    else FAIL=$((FAIL+1)); RESULTS+=("FAIL  $1  ${3:-}"); say "FAIL  $1  ${3:-}"; fi
}

MOCK_PID=; EMU_PID=
start_mock() {
    python3 "$HERE/mock_abs.py" --port "$PORT" --seed-token "$SEED_TOKEN" > "$OUT/mock.log" 2>&1 &
    MOCK_PID=$!
    for _ in $(seq 20); do curl -fs "http://127.0.0.1:$PORT/ping" >/dev/null 2>&1 && return 0; sleep 0.3; done
    say "mock server did not start"; return 1
}
stop_mock() { [ -n "$MOCK_PID" ] && kill "$MOCK_PID" 2>/dev/null; wait "$MOCK_PID" 2>/dev/null; MOCK_PID=; }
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
    A shell "run-as $PKG sh -c 'cat > files/dev-cmd.txt'" <<<"$1"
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

# ---- Scenario 1: first run on build A ----
say "=== S1 first run (build A) ==="
A install -r -g "$APKS/oriel-A.apk" >> "$OUT/install.log" 2>&1; check "S1 install A" $? "$(tail -1 "$OUT/install.log")"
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
wait_text s2-library-A 90 "Recently" ; r=$?
shot s2-library-A >/dev/null
check "S2 library titles visible (OCR)" $r "see $OUT/s2-library-A.png"
mock_has GET /api/libraries 200; check "S2 mock served /api/libraries 200" $?
mock_has GET /api/libraries/850bfee2-177f-57f1-a7aa-2a41c8bc833c/items 200; check "S2 mock served library items 200" $?
mocklog > "$OUT/s2-mock-requests.json"; applog > "$OUT/s2-app.log"
st=$(core_status); echo "$st" | grep -q 'loggedIn=1 books=[1-9]'; check "S2 core status loggedIn with books ($st)" $?

# ---- Scenario 3: update A -> B over the top ----
say "=== S3 adb install -r build B over A ==="
say "before: $(version)"
A install -r -g "$APKS/oriel-B.apk" >> "$OUT/install.log" 2>&1; check "S3 install -r B" $? "$(tail -1 "$OUT/install.log")"
say "after:  $(version)"
A shell dumpsys package $PKG | grep -q 'versionCode=201'; check "S3 versionCode is 201 after the update" $?
curl -fs -X POST "http://127.0.0.1:$PORT/__mock/reset" >/dev/null
launch
wait_text s3-after-update 90 "Recently" ; r=$?
shot s3-after-update >/dev/null
check "S3 still signed in and library visible after the update (OCR)" $r "see $OUT/s3-after-update.png"
shot_has s3-signin-check "Connect" "server"; [ $? = 0 ] && x=1 || x=0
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
wait_text s4-offline 90 "Recently" ; r=$?
shot s4-offline >/dev/null
check "S4 cached library opens with the server down (OCR)" $r "see $OUT/s4-offline.png"
shot_has s4-signin-check "Connect" "server"; [ $? = 0 ] && x=1 || x=0
check "S4 not signed out while offline" $((x)) "$OUT/s4-signin-check.png"
applog > "$OUT/s4-app.log"
start_mock

# ---- Scenario 5: sign out, form prefills nothing sensitive ----
say "=== S5 sign out ==="
force_stop
launch
wait_text s5-home 60 "Recently"
tap_last() { local f xy; f=$(shot tap-tmp); xy=$(python3 "$HERE/ocr.py" findlast "$f" "$1") || return 1; A shell input tap $xy; }
shot s5-nav >/dev/null
tap_last "Settings"; sleep 2
shot s5-settings >/dev/null
tap_last "Out"; sleep 2          # the "Sign Out" row opens the confirm sheet
shot s5-signout-dialog >/dev/null
A shell input tap 540 1975; sleep 2   # the sheet's blue Sign Out button (white-on-blue text defeats OCR; fixed AVD 1080x2340)
if wait_text s5-after-signout 30 "Connect" "server"; then
    python3 "$HERE/ocr.py" text "$OUT/s5-after-signout.png" > "$OUT/s5-signin-form.txt"
    check "S5 sign-in form shown after sign out" 0
    # the form must not prefill the password or a token; the screenshot text must not hold them either
    if grep -qiE "smoke-password|SEED\.access" "$OUT/s5-signin-form.txt"; then check "S5 form shows no password or token" 1 "$OUT/s5-after-signout.png"; else check "S5 form shows no password or token" 0; fi
    if grep -qi "10.0.2.2" "$OUT/s5-signin-form.txt"; then say "NOTE: server address is prefilled after sign out (not sensitive): see $OUT/s5-after-signout.png"; fi
    if A shell "run-as $PKG sh -c 'cat files/*.ini shared_prefs/* 2>/dev/null'" | grep -qiE "smoke-password|SEED\.access"; then check "S5 no token or password left in app files after sign out" 1; else check "S5 no token or password left in app files after sign out" 0; fi
    force_stop; launch
    if wait_text s5-restart 60 "Connect" "server"; then check "S5 stays signed out after a restart" 0; else check "S5 stays signed out after a restart" 1 "$OUT/s5-restart.png"; fi
else
    check "S5 sign out reached the sign-in form" 1 "navigation by OCR failed; see $OUT/s5-*.png"
fi

# ---- Scenario 6: real typed sign-in (refresh token), access token expires, update A -> B ----
say "=== S6 typed login on A, access token expired, update to B (refresh path) ==="
force_stop
A install -r -d -g "$APKS/oriel-A.apk" >> "$OUT/install.log" 2>&1
A shell dumpsys package $PKG | grep -q 'versionCode=200'; check "S6 back on build A (versionCode 200)" $?
curl -fs -X POST "http://127.0.0.1:$PORT/__mock/reset" >/dev/null
launch
A shell settings put secure show_ime_with_hard_keyboard 0    # no soft keyboard: it races with `input text` and drops characters
typed=1
for attempt in 1 2 3; do
    wait_text s6-form 60 "Connect" "server" || break
    A shell input tap 540 770;  sleep 1; A shell input text "$SERVER"; sleep 1
    if [ "$API" -ge 34 ]; then
        A shell input keyevent KEYCODE_TAB; sleep 1; A shell input text alice; sleep 1
        A shell input keyevent KEYCODE_TAB; sleep 1; A shell input text smoke-password; sleep 1
    else   # Tab does not move the focus reliably on older images (the text lands in the wrong field): tap the fields (layout with the http warning showing)
        A shell input tap 540 1165; sleep 1; A shell input text alice; sleep 1
        A shell input tap 540 1450; sleep 1; A shell input text smoke-password; sleep 1
    fi
    shot s6-form-filled >/dev/null
    if python3 "$HERE/ocr.py" has "$OUT/s6-form-filled.png" "http://10.0.2.2:$PORT" alice; then typed=0; break; fi
    say "typing went wrong (attempt $attempt), restarting the form"; force_stop; launch
done
if [ $typed = 0 ]; then
    A shell input keyevent KEYCODE_ENTER; sleep 3
    shot_has s6-submit-chk "Connect" "server" && A shell input tap 540 $([ "$API" -ge 34 ] && echo 1855 || echo 1825)   # Enter did not submit: tap Sign In (position with the http warning showing)
    wait_text s6-library-A 60 "Recently"; check "S6 typed sign-in loads the library on A (OCR)" $? "$OUT/s6-library-A.png"
    mock_has POST /login 200; check "S6 mock saw POST /login 200" $?
else
    check "S6 could type into the sign-in form" 1 "$OUT/s6-form-filled.png"
fi
sleep 3
curl -fs -X POST "http://127.0.0.1:$PORT/__mock/expire" >/dev/null     # every access token is now dead, the refresh token still works
curl -fs -X POST "http://127.0.0.1:$PORT/__mock/reset-log" >/dev/null 2>&1
A install -r -g "$APKS/oriel-B.apk" >> "$OUT/install.log" 2>&1; check "S6 install -r B" $? "$(tail -1 "$OUT/install.log")"
launch
wait_text s6-after-update 90 "Recently"; r=$?
shot s6-after-update >/dev/null
check "S6 signed in after update with an expired access token (OCR)" $r "$OUT/s6-after-update.png"
shot_has s6-signin-check "Connect" "server"; [ $? = 0 ] && x=1 || x=0
check "S6 no sign-in page after update" $((x)) "$OUT/s6-signin-check.png"
mock_wait 30 POST /auth/refresh 200; check "S6 app refreshed the session (POST /auth/refresh 200)" $?
mock_wait 30 GET /api/libraries/850bfee2-177f-57f1-a7aa-2a41c8bc833c/items 200; check "S6 library fetched after refresh (200)" $?
mocklog > "$OUT/s6-mock-requests.json"; applog > "$OUT/s6-app.log"

# ---- Scenario 7: R2-6 playback and download services on this API level (guards for calls newer than minSdk 28) ----
say "=== S7 services on API $(A shell getprop ro.build.version.sdk | tr -d '\r'): playback service, media button, download ==="
core_pid() { A shell ps -A 2>/dev/null | tr -d '\r' | awk '$NF=="'$PKG':core"{print $2; exit}'; }
crash_lines() { A logcat -d 2>/dev/null | grep -E "FATAL EXCEPTION|NoSuchMethodError|NoSuchFieldError|NoClassDefFoundError|AbstractMethodError|IllegalAccessError|Process: $PKG|SecurityException.*org\.oriel" ; }
crash_check() {   # crash_check <label>: no crash lines in logcat since the last `logcat -c`, and the core process is still the one we saw
    local c; c=$(crash_lines | head -5)
    [ -z "$c" ]; check "S7 $1: no FATAL EXCEPTION / NoSuchMethodError in logcat" $? "$c"
    A logcat -d > "$OUT/s7-logcat-$2.txt" 2>&1
}
A uninstall $PKG >/dev/null 2>&1; A install -r -g "$APKS/oriel-B.apk" >> "$OUT/install.log" 2>&1; A shell pm grant $PKG android.permission.POST_NOTIFICATIONS 2>/dev/null
seed; curl -fs -X POST "http://127.0.0.1:$PORT/__mock/reset" >/dev/null   # S7 starts from a known signed-in state, whatever S6 left behind
launch
wait_text s7-library 90 "Recently"; check "S7 signed in with the library showing (seeded)" $? "$OUT/s7-library.png"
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
    A shell dumpsys notification --noredact 2>/dev/null | grep -c "org.oriel" > "$OUT/s7-notif-count.txt"
else
    check "S7 found a library book to download" 1 "dev-cmd books returned nothing"
fi

# ---- summary ----
say "=== SUMMARY ($PASS passed, $FAIL failed) ==="
printf '%s\n' "${RESULTS[@]}" | tee "$OUT/summary.txt"
say "output: $OUT"
[ "$FAIL" = 0 ]
