#!/usr/bin/env bash
# Phone Now Playing renders: mockups/mobile/mobile-{nowplaying,speed,sleep,chapters,...}-{phone,tablet}-{light,dark}.png
# Light on the lab box: nice + ionice, software rendering.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$(dirname "$here")"
build="${ABP_RENDER_BUILD:-$root/build/mockups-render}"
nice -n 19 ionice -c3 cmake -S "$here/render" -B "$build" -DCMAKE_BUILD_TYPE=Release >/dev/null
nice -n 19 ionice -c3 cmake --build "$build" -j2 >/dev/null
export QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software QT_FORCE_STDERR_LOGGING=1
mkdir -p "$here/mobile"
log="$(mktemp)"; trap 'rm -f "$log"' EXIT
for scheme in light dark; do
  nice -n 19 ionice -c3 "$build/abp-render-mobile" "$root" "$here/mobile" "$scheme" 2>&1 | tee -a "$log"
done
if grep -qv '^wrote ' "$log"; then echo "QML warnings above" >&2; exit 1; fi
