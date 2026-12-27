#!/usr/bin/env bash
# Renders the sign-in onboarding sketch to mockups/onboarding/onboarding-<scene>-<phone|tablet>-<light|dark>.png.
# Low priority on the lab box: nice + ionice, software rendering, -j2.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$(dirname "$here")"
build="${ABP_RENDER_BUILD:-$root/build/mockups-render}"
nice -n 19 ionice -c3 cmake -S "$here/render" -B "$build" -DCMAKE_BUILD_TYPE=Release >/dev/null
nice -n 19 ionice -c3 cmake --build "$build" --target abp-render-onboarding -j2 >/dev/null
export QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software QT_FORCE_STDERR_LOGGING=1
mkdir -p "$here/onboarding"
log="$(mktemp)"; trap 'rm -f "$log"' EXIT
for scheme in light dark; do
  nice -n 19 ionice -c3 "$build/abp-render-onboarding" "$root" "$here/onboarding" "$scheme" 2>&1 | tee -a "$log"
done
if grep -qv '^wrote ' "$log"; then echo "QML warnings above" >&2; exit 1; fi
