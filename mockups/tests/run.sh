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
for t in tst_ui tst_mobile_m1 tst_mobile_nowplaying tst_mobile_finished tst_up_next tst_mobile_library tst_book_menu tst_mobile_reader tst_continue tst_filtered_model tst_seek_guard tst_reader_keys tst_sync tst_mobile_r3u tst_r3u tst_r3u_desktop tst_desktop_r3u tst_mobile_r3u2; do
  $LOWPRIO "${QMLTESTRUNNER:-/usr/lib/qt6/bin/qmltestrunner}" -input "$here/$t.qml" -import "$here/../../qml" "$@"
done
# the phone ships Basic: colour checks must run under it, not Fusion
QT_QUICK_CONTROLS_STYLE=Basic $LOWPRIO "${QMLTESTRUNNER:-/usr/lib/qt6/bin/qmltestrunner}" -input "$here/tst_button_contrast.qml" -import "$here/../../qml" "$@"
