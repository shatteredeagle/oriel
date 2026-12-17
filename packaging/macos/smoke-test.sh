#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Launch smoke test for a built oriel.app: copies it to a temp dir, starts it with a scrubbed environment
# (no Qt/QML env vars, real cocoa platform, no build tree reachable through qt.conf), requires it to still be
# running after 8 s and the log to be free of QML load errors. Exit non-zero on failure.
# Usage: packaging/macos/smoke-test.sh path/to/oriel.app
set -uo pipefail
src="${1:?usage: smoke-test.sh path/to/oriel.app}"
[[ -d "$src/Contents/MacOS" ]] || { echo "smoke: not an app bundle: $src" >&2; exit 2; }
tmp="$(mktemp -d "${TMPDIR:-/tmp}/oriel-smoke.XXXXXX")"
pid=""
cleanup() { if [[ -n "$pid" ]]; then kill "$pid" 2>/dev/null; sleep 0.5; kill -9 "$pid" 2>/dev/null; wait "$pid" 2>/dev/null; fi; rm -rf "$tmp"; }
trap cleanup EXIT
cp -R "$src" "$tmp/oriel.app"
app="$tmp/oriel.app"; log="$tmp/smoke.log"; fail=0

# The packaged app must not point at the machine it was built on.
if grep -qE '^[[:space:]]*(QmlImports|Imports|Plugins|Prefix)[[:space:]]*=[[:space:]]*/' "$app/Contents/Resources/qt.conf" 2>/dev/null; then
  echo "smoke FAIL: qt.conf has an absolute path:"; cat "$app/Contents/Resources/qt.conf"; fail=1
fi

env -i HOME="$tmp/home" PATH=/usr/bin:/bin TMPDIR="$tmp" \
  QT_LOGGING_RULES="qt.qml.import*=false" \
  "$app/Contents/MacOS/oriel" >"$log" 2>&1 &
pid=$!
sleep 8
if ! kill -0 "$pid" 2>/dev/null; then
  wait "$pid"; echo "smoke FAIL: app exited within 8 s (status $?)"; fail=1; pid=""
fi
for pat in 'failed to load' 'no type named' 'is not installed' 'Cannot assign'; do
  if grep -qi "$pat" "$log"; then echo "smoke FAIL: log contains '$pat'"; fail=1; fi
done
if (( fail )); then echo "--- app log ---"; cat "$log"; exit 1; fi
echo "smoke OK: $src starts and stays up for 8 s with a clean log"
