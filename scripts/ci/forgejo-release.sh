#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Create a Forgejo release and attach files, through the API.
#   scripts/ci/forgejo-release.sh create <tag> <title> <notes-file> [prerelease: true|false]
#   scripts/ci/forgejo-release.sh upload <tag> <file>...
# Environment: FORGEJO_URL (https://host, no trailing slash), FORGEJO_REPO (owner/name), RELEASE_TOKEN
# (in a workflow: ${{ github.token }}). Only ids and file names are printed, never the token.
set -euo pipefail
: "${FORGEJO_URL:?}" "${FORGEJO_REPO:?}" "${RELEASE_TOKEN:?}"
api="${FORGEJO_URL%/}/api/v1/repos/$FORGEJO_REPO"
auth=(-H "Authorization: token $RELEASE_TOKEN")
cmd="${1:?create|upload}"; shift
case "$cmd" in
  create)
    tag="$1"; title="$2"; notes="$3"; pre="${4:-false}"
    body="$(jq -n --arg tag "$tag" --arg name "$title" --rawfile notes "$notes" --argjson pre "$pre" \
      '{tag_name:$tag, name:$name, body:$notes, draft:false, prerelease:$pre}')"
    id="$(curl -fsS -X POST "$api/releases" "${auth[@]}" -H 'Content-Type: application/json' -d "$body" | jq -r .id)"
    test -n "$id" && test "$id" != null
    echo "created release $id for $tag" ;;
  upload)
    tag="$1"; shift
    id="$(curl -fsS "${auth[@]}" "$api/releases/tags/$tag" | jq -r .id)"
    test -n "$id" && test "$id" != null
    for f in "$@"; do
      curl -fsS -X POST "$api/releases/$id/assets?name=$(basename "$f")" "${auth[@]}" -F "attachment=@$f" >/dev/null
      echo "uploaded $(basename "$f") to release $id"
    done ;;
  *) echo "usage: $0 create|upload ..." >&2; exit 2 ;;
esac
