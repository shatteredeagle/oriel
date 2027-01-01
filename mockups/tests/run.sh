#!/usr/bin/env bash
# UI behaviour tests against the mock layer. Offscreen, low priority.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
scratch="$(mktemp -d)"; trap 'rm -rf "$scratch"' EXIT
export XDG_CONFIG_HOME="$scratch" QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software QT_QUICK_CONTROLS_STYLE=Fusion QT_FORCE_STDERR_LOGGING=1
LOWPRIO="nice -n 19"; command -v ionice >/dev/null && LOWPRIO="nice -n 19 ionice -c3"
python3 "$here/a11y_lint.py"
python3 "$here/plaintext_lint.py"
# one qmltestrunner run per file (it only takes the last -input)
# A QML warning that points at a real defect fails the run, even when every test passes: "Unable to assign" (a binding that
# gives a property the wrong type) and "Binding loop". The output is shown as usual; the check runs after the last suite.
QTR="${QMLTESTRUNNER:-/usr/lib/qt6/bin/qmltestrunner}"
log="$scratch/qml-run.log"; : > "$log"
fail=0
runsuite() {   # runsuite <file> [args...]; keeps the exit status of the runner
  local rc
  set +e
  $LOWPRIO "$QTR" -input "$1" -import "$here/../../qml" "${@:2}" 2>&1 | tee -a "$log"
  rc=${PIPESTATUS[0]}
  set -e
  [ "$rc" -eq 0 ] || fail=1
}
for t in tst_ui tst_mobile_m1 tst_mobile_nowplaying tst_mobile_finished tst_up_next tst_mobile_library tst_book_menu tst_mobile_reader tst_continue tst_filtered_model tst_seek_guard tst_reader_keys tst_sync tst_mobile_r3u tst_r3u tst_r3u_desktop tst_desktop_r3u tst_mobile_r3u2 tst_library_perf tst_ux_leftovers tst_server_marker tst_updates tst_onboarding tst_onboarding_invite; do
  [ -f "$here/$t.qml" ] || continue
  runsuite "$here/$t.qml" "$@"
done
# the phone ships Basic: colour checks must run under it, not Fusion
QT_QUICK_CONTROLS_STYLE=Basic runsuite "$here/tst_button_contrast.qml" "$@"
if grep -nE 'Unable to assign|Binding loop|ReferenceError' "$log"; then
  echo "run.sh: the QML above warns about a defect ('Unable to assign', 'Binding loop' or 'ReferenceError'); fix the binding, do not allow-list it" >&2
  fail=1
fi
exit $fail
