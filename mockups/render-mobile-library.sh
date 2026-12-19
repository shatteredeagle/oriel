#!/usr/bin/env bash
# Renders the phone screens of M2 (library, series and authors, title page, sheets) to mockups/mobile/:
# phone 360x800 and tablet 840x1280, light and dark. Low priority, software rendering.
#   mockups/render-mobile-library.sh [name-filter ...]       e.g.  mockups/render-mobile.sh book-merged
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
build="${ABP_RENDER_BUILD:-$here/../build/mockups-render-mobile}"
out="$here/mobile"; mkdir -p "$out"
nice -n 19 ionice -c3 cmake -S "$here/render-mobile" -B "$build" -DCMAKE_BUILD_TYPE=Release >/dev/null
nice -n 19 ionice -c3 cmake --build "$build" -j2 >/dev/null
export QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software QT_FORCE_STDERR_LOGGING=1
log="$(mktemp)"; trap 'rm -f "$log"' EXIT
for scheme in light dark; do
  nice -n 19 ionice -c3 "$build/abp-render-mobile" "$here/render-mobile/M2Scenes.qml" "$out" "$scheme" "$@" 2>&1 | tee -a "$log"
done
# any QML warning fails the run
if grep -qv '^wrote ' "$log"; then echo "QML warnings above" >&2; exit 1; fi
