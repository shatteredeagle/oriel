#!/usr/bin/env bash
# Reproduce every PNG in mockups/. Run from anywhere. Light on the lab box:
# nice + ionice, software rendering, -j2 build.
#   mockups/render.sh [scene ...]
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$(dirname "$here")"
build="${ABP_RENDER_BUILD:-$root/build/mockups-render}"
python3 "$here/gen_mock_data.py"
nice -n 19 ionice -c3 cmake -S "$here/render" -B "$build" -DCMAKE_BUILD_TYPE=Release >/dev/null
nice -n 19 ionice -c3 cmake --build "$build" -j2 >/dev/null
export QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software QT_FORCE_STDERR_LOGGING=1
log="$(mktemp)"; trap 'rm -f "$log"' EXIT
for scheme in light dark; do
  nice -n 19 ionice -c3 "$build/abp-render" "$root/qml" "$here" "$scheme" "$@" 2>&1 | tee -a "$log"
done
python3 "$here/shrink_png.py"
# any QML warning (binding loop, TypeError, unknown property...) fails the run
if grep -qv '^wrote ' "$log"; then echo "QML warnings above" >&2; exit 1; fi
