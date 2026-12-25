#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Checks a populated AppDir (and, with a third argument, the packed AppImage) before it is released:
#   1. every libQt6*.so in AppDir/usr/lib is identical (apart from its run path) to the one in the Qt kit (linuxdeploy resolves libraries through
#      ldd and keeps the first copy it finds, so a distribution Qt on the build host would silently replace the official one),
#   2. no bundled ELF file needs a glibc symbol version above the target (default 2.34, the oldest the official Qt 6.12 needs),
#   3. the AppImage starts under QT_QPA_PLATFORM=offscreen, stays up for a few seconds and logs its own version header.
# Usage: packaging/linux/check-appimage.sh <AppDir> <Qt kit dir (contains lib/)> [<file.AppImage> <version>]
#        MAX_GLIBC=2.34 overrides the glibc ceiling. Exit non-zero on any failure.
set -uo pipefail
appdir="${1:?usage: check-appimage.sh <AppDir> <qt-kit-dir> [appimage version]}"
qt="${2:?usage: check-appimage.sh <AppDir> <qt-kit-dir> [appimage version]}"
image="${3:-}"; version="${4:-}"
max="${MAX_GLIBC:-2.34}"
fail=0

# 1. Qt libraries come from the official kit
n=0
for f in "$appdir"/usr/lib/libQt6*.so*; do
  [[ -e "$f" ]] || continue
  name="$(basename "$f")"; n=$((n+1))
  if [[ ! -e "$qt/lib/$name" ]]; then echo "FAIL: $name is bundled but is not in the Qt kit $qt/lib"; fail=1
  elif ! cmp -s "$f" "$qt/lib/$name"; then
    # linuxdeploy rewrites the run path of the libraries it deploys; that alone is not a different library
    cmpdir="$(mktemp -d)"; cp -L "$f" "$cmpdir/a"; cp -L "$qt/lib/$name" "$cmpdir/b"
    patchelf --remove-rpath "$cmpdir/a" "$cmpdir/b" 2>/dev/null
    cmp -s "$cmpdir/a" "$cmpdir/b" || { echo "FAIL: $name differs from the Qt kit copy (a host Qt was bundled)"; fail=1; }
    rm -rf "$cmpdir"
  fi
done
[[ $n -gt 0 ]] || { echo "FAIL: no libQt6*.so in $appdir/usr/lib"; fail=1; }
echo "check-appimage: $n Qt libraries compared with $qt/lib"

# 2. glibc ceiling over every ELF file in the AppDir
worst="0"; worst_file=""
while IFS= read -r -d '' f; do
  head -c4 "$f" 2>/dev/null | grep -q 'ELF' || continue
  v="$(objdump -T "$f" 2>/dev/null | grep -o 'GLIBC_[0-9][0-9.]*' | sed 's/GLIBC_//' | sort -uV | tail -1)"
  [[ -n "$v" ]] || continue
  if [[ "$(printf '%s\n%s\n' "$worst" "$v" | sort -V | tail -1)" != "$worst" ]]; then worst="$v"; worst_file="${f#"$appdir"/}"; fi
  if [[ "$(printf '%s\n%s\n' "$max" "$v" | sort -V | tail -1)" != "$max" ]]; then echo "FAIL: ${f#"$appdir"/} needs GLIBC_$v (ceiling $max)"; fail=1; fi
done < <(find "$appdir/usr" -type f \( -name '*.so*' -o -perm -u+x \) -print0)
echo "check-appimage: highest glibc requirement is $worst ($worst_file), ceiling $max"

# 3. it starts
if [[ -n "$image" ]]; then
  tmp="$(mktemp -d)"; trap 'rm -rf "$tmp"' EXIT
  log="$tmp/run.log"
  env -i HOME="$tmp/home" PATH=/usr/bin:/bin TMPDIR="$tmp" XDG_RUNTIME_DIR="$tmp" APPIMAGE_EXTRACT_AND_RUN=1 \
    QT_QPA_PLATFORM=offscreen ORIEL_MULTI_INSTANCE=1 QT_LOGGING_RULES="qt.qml.import*=false" \
    timeout 10 "$image" >"$log" 2>&1
  rc=$?
  # 124 = still running when the timeout hit, which is what a GUI app that started correctly does
  if [[ $rc -ne 124 && $rc -ne 0 ]]; then echo "FAIL: the AppImage exited with status $rc within 10 s"; fail=1; fi
  if grep -qE 'error while loading shared libraries|version `GLIBC|version `GLIBCXX|cannot open shared object|failed to load|no type named|Cannot load library' "$log"; then
    echo "FAIL: the start-up log reports a loader or QML error:"; grep -E 'error while loading|GLIBC|cannot open shared|failed to load|no type named|Cannot load' "$log" | head -5; fail=1
  fi
  if [[ -n "$version" ]] && ! grep -q "Oriel $version (Qt" "$log"; then echo "FAIL: log header 'Oriel $version' not found"; fail=1; fi
  echo "check-appimage: start-up log (first lines):"; head -5 "$log"
fi
[[ $fail -eq 0 ]] && echo "check-appimage: OK" || { echo "check-appimage: FAILED"; exit 1; }
