#!/usr/bin/env bash
# UI behaviour tests against the mock layer. Offscreen, low priority.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
scratch="$(mktemp -d)"; trap 'rm -rf "$scratch"' EXIT
export XDG_CONFIG_HOME="$scratch" QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software QT_QUICK_CONTROLS_STYLE=Fusion QT_FORCE_STDERR_LOGGING=1
python3 "$here/a11y_lint.py"
nice -n 19 ionice -c3 /usr/lib/qt6/bin/qmltestrunner -input "$here/tst_ui.qml" -import "$here/../../qml" "$@"
# phone screens (M2: library, series/authors, title page, book sheet)
nice -n 19 ionice -c3 /usr/lib/qt6/bin/qmltestrunner -input "$here/tst_mobile_library.qml" -import "$here/../../qml" "$@"
