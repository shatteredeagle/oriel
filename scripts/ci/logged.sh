#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Run a command and keep a copy of its output on the machine, because Forgejo job logs are not reachable through the API.
#   scripts/ci/logged.sh <name> <command> [args...]
# The log goes to ~/.cache/oriel-ci/logs/<name>-<timestamp>.log (the newest 20 are kept); the exit status is the command's.
set -uo pipefail
name="${1:?usage: logged.sh <name> <command> [args...]}"; shift
dir="${ORIEL_CI_LOG_DIR:-$HOME/.cache/oriel-ci/logs}"
mkdir -p "$dir"
log="$dir/$name-$(date +%Y%m%d-%H%M%S).log"
{ echo "# $(date) host=$(hostname) cmd=$*"; } > "$log"
"$@" 2>&1 | tee -a "$log"
rc=${PIPESTATUS[0]}
echo "# exit $rc" >> "$log"
# shellcheck disable=SC2012
ls -1t "$dir/$name"-*.log 2>/dev/null | tail -n +21 | while read -r old; do rm -f "$old"; done
exit "$rc"
