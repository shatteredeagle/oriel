#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Fails (exit 1) if a staged package would ship an FFmpeg that is not LGPL-only, or GPL-only
# codec libraries that Qt Multimedia's FFmpeg backend pulls in.
#
#   packaging/check-ffmpeg-license.sh <staging-dir> [<staging-dir> ...]
#
# Why: Qt Multimedia's FFmpeg plugin links whatever libav* is on the build machine. A distro FFmpeg
# is often built with --enable-gpl (x264/x265 etc.), which would put the whole bundle under the GPL
# and break the LGPL terms Oriel relies on (see docs/licensing.md). Qt's own online-installer
# binaries ship an LGPL FFmpeg; build releases against those.
#
# Checks: (1) every bundled libavcodec/avformat/avutil/swresample/swscale/postproc for the
# configure flags --enable-gpl, --enable-nonfree and a "license: GPL" / "nonfree" banner;
# (2) bundled GPL-only or non-redistributable codec libraries by file name.
# A directory without any libav* is reported and passes, unless REQUIRE_FFMPEG=1 (then it fails:
# the app would fall back to a system FFmpeg at run time that we cannot vouch for).
set -uo pipefail
[[ $# -ge 1 ]] || { echo "usage: $0 <staging-dir>..." >&2; exit 2; }

bad=0; found=0
note() { printf '%s\n' "$*" >&2; }

for dir in "$@"; do
  [[ -d "$dir" ]] || { note "ERROR: not a directory: $dir"; exit 2; }
  while IFS= read -r -d '' f; do
    found=$((found+1))
    # -a: treat binary as text; -o: only the matching bytes. Works with GNU and BSD/macOS grep.
    hits="$(LC_ALL=C grep -a -o -E -e '--enable-(gpl|nonfree|version3)' -e 'license: (GPL|nonfree)[A-Za-z0-9 .]*' -e 'libav[a-z]+ license: [A-Za-z0-9 .]*' "$f" 2>/dev/null | sort -u)"
    if grep -q -E 'enable-gpl|enable-nonfree|license: (GPL|nonfree)' <<<"$hits"; then
      note "FAIL  $f"; sed 's/^/        /' <<<"$hits" >&2; bad=1
    elif grep -q 'enable-version3' <<<"$hits"; then
      note "WARN  $f built with --enable-version3 (LGPL-3.0 or later): allowed, but the notices must say LGPL-3.0 for FFmpeg."
    else
      note "ok    $f"
    fi
  done < <(find "$dir" \( -type f -o -type l \) \( -name 'libavcodec*' -o -name 'libavformat*' -o -name 'libavutil*' \
      -o -name 'libswresample*' -o -name 'libswscale*' -o -name 'libpostproc*' -o -name 'libavfilter*' -o -name 'libavdevice*' \
      -o -name 'avcodec-*.dll' -o -name 'avformat-*.dll' -o -name 'avutil-*.dll' -o -name 'swresample-*.dll' -o -name 'swscale-*.dll' \) \
      -not -name '*.a' -not -name '*.h' -print0)

  # GPL-only / non-free codec libraries (a bundled copy means the FFmpeg was configured against them).
  while IFS= read -r -d '' f; do
    note "FAIL  $f is a GPL-only or non-redistributable codec library and must not be bundled"; bad=1
  done < <(find "$dir" \( -type f -o -type l \) \( -name 'libx264*' -o -name 'libx265*' -o -name 'libxvidcore*' \
      -o -name 'libfdk-aac*' -o -name 'libvidstab*' -o -name 'librubberband*' -o -name 'libpostproc*' \
      -o -name 'libdvdnav*' -o -name 'libdvdread*' -o -name 'libzimg*' -o -name 'libfrei0r*' \) -print0)
done

if (( found == 0 )); then
  if [[ "${REQUIRE_FFMPEG:-0}" == 1 ]]; then note "FAIL  no bundled FFmpeg found and REQUIRE_FFMPEG=1"; exit 1; fi
  note "NOTE  no bundled libavcodec/libavformat found in: $*. Audio would use a system FFmpeg or GStreamer at run time; this script cannot vouch for it."
fi

if (( bad )); then
  cat >&2 <<'MSG'

FFmpeg licence check FAILED. The bundled FFmpeg (or a GPL-only codec library next to it) is not LGPL-only.
Do not ship this package. Build against Qt's official binaries instead of the distribution's Qt/FFmpeg
(online installer or `aqt install-qt`, which ship an LGPL FFmpeg inside Qt Multimedia), then rerun.
Details: docs/licensing.md, section "FFmpeg".
MSG
  exit 1
fi
echo "FFmpeg licence check passed ($found libav* file(s) inspected)."
