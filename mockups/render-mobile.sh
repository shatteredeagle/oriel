#!/usr/bin/env bash
# Renders the phone shell scenes (mockups/render/scenes/*.json) to mockups/mobile/*.png, light and dark.
# Low priority on the lab box: nice + ionice, software rendering, -j2.
#   mockups/render-mobile.sh [scene ...]      e.g. mobile-shell-home-phone-light
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$(dirname "$here")"
build="${ABP_RENDER_BUILD:-$root/build/mockups-render}"
nice -n 19 ionice -c3 cmake -S "$here/render" -B "$build" -DCMAKE_BUILD_TYPE=Release >/dev/null
nice -n 19 ionice -c3 cmake --build "$build" --target abp-render-mobile -j2 >/dev/null
export QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software QT_FORCE_STDERR_LOGGING=1
log="$(mktemp)"; trap 'rm -f "$log"' EXIT
for scheme in light dark; do
  nice -n 19 ionice -c3 "$build/abp-render-mobile" "$root/qml" "$here/render/scenes" "$here/mobile" "$scheme" "$@" 2>&1 | tee -a "$log"
done
# any QML warning (binding loop, TypeError, unknown property...) fails the run
if grep -qv '^wrote ' "$log"; then echo "QML warnings above" >&2; exit 1; fi
