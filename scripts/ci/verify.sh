#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Cheap checks, no Qt and no compiler (the Forgejo `verify` job, runnable by hand).
#   scripts/ci/verify.sh
# - shell syntax of every tracked *.sh
# - workflow YAML parses (both .forgejo/ and .github/)
# - a11y lint of the QML (mockups/tests/a11y_lint.py)
# - plain-text lint of the QML: server/book text never rendered as markup (mockups/tests/plaintext_lint.py)
# - SPDX header report (report only: it lists files that lack one, it does not fail)
# - CHANGELOG section for the CMake version (report only; scripts/ci/check-tag-version.sh enforces it at tag time)
set -euo pipefail
cd "$(dirname "$0")/../.."
fail=0

echo "== shell syntax"
while IFS= read -r f; do
  bash -n "$f" || { echo "syntax error: $f" >&2; fail=1; }
done < <(git ls-files '*.sh')

echo "== workflow yaml"
python3 - <<'PY' || fail=1
import glob, sys
try:
    import yaml
except ImportError:
    print("python yaml not installed, skipping"); sys.exit(0)
bad = 0
for f in sorted(glob.glob(".forgejo/workflows/*.yml") + glob.glob(".github/workflows/*.yml")):
    try:
        d = yaml.safe_load(open(f))
        assert isinstance(d, dict) and "jobs" in d, "no jobs"
        print("ok", f)
    except Exception as e:
        print("BAD", f, e); bad = 1
sys.exit(bad)
PY

echo "== a11y lint"
python3 mockups/tests/a11y_lint.py || fail=1
python3 mockups/tests/plaintext_lint.py || fail=1

echo "== SPDX headers (report only)"
python3 scripts/add-spdx-headers.py | tail -n 5 || true

echo "== release notes for the CMake version (report only)"
ver="$(sed -n 's/^project(oriel VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)"
if scripts/release-notes.sh "$ver" >/dev/null 2>&1; then
  echo "CHANGELOG has notes for $ver"
else
  echo "note: no CHANGELOG section for $ver yet (needed only when tagging)"
fi

exit "$fail"
