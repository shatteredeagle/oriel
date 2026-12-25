#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Create a Forgejo release and attach files, through the API.
#   scripts/ci/forgejo-release.sh create <tag> <title> <notes-file> [prerelease: true|false] [draft: true|false]
#   scripts/ci/forgejo-release.sh upload <tag> <file>...
#   scripts/ci/forgejo-release.sh assets <tag>          prints "name url" per asset
# Environment: FORGEJO_URL (https://host, no trailing slash), FORGEJO_REPO (owner/name), RELEASE_TOKEN
# (in a workflow: ${{ github.token }}). Only ids and file names are printed, never the token.
set -euo pipefail
: "${FORGEJO_URL:?}" "${FORGEJO_REPO:?}" "${RELEASE_TOKEN:?}"
api="${FORGEJO_URL%/}/api/v1/repos/$FORGEJO_REPO"
auth=(-H "Authorization: token $RELEASE_TOKEN")
cmd="${1:?create|upload|assets}"; shift
# the release for a tag, drafts included (GET /releases/tags/<tag> does not return a draft)
release_json() { curl -fsS "${auth[@]}" "$api/releases?limit=50" | jq -c --arg t "$1" '[.[]|select(.tag_name==$t)][0]'; }
case "$cmd" in
  create)
    tag="$1"; title="$2"; notes="$3"; pre="${4:-false}"; draft="${5:-false}"
    # a re-run must not add a second release for the tag: reuse a draft that is already there, refuse a published one
    existing="$(release_json "$tag")"
    if [ -n "$existing" ] && [ "$existing" != null ]; then
      if [ "$(echo "$existing" | jq -r .draft)" = true ]; then echo "reusing the existing draft release $(echo "$existing" | jq -r .id) for $tag"; exit 0; fi
      echo "a published release for $tag already exists" >&2; exit 1
    fi
    body="$(jq -n --arg tag "$tag" --arg name "$title" --rawfile notes "$notes" --argjson pre "$pre" --argjson draft "$draft" \
      '{tag_name:$tag, name:$name, body:$notes, draft:$draft, prerelease:$pre}')"
    id="$(curl -fsS -X POST "$api/releases" "${auth[@]}" -H 'Content-Type: application/json' -d "$body" | jq -r .id)"
    test -n "$id" && test "$id" != null
    echo "created release $id for $tag" ;;
  upload)
    tag="$1"; shift
    id="$(release_json "$tag" | jq -r .id)"
    test -n "$id" && test "$id" != null
    for f in "$@"; do
      curl -fsS -X POST "$api/releases/$id/assets?name=$(basename "$f")" "${auth[@]}" -F "attachment=@$f" >/dev/null
      echo "uploaded $(basename "$f") to release $id"
    done ;;
  assets)   # one "name url" line per asset
    release_json "$1" | jq -r '.assets[]|"\(.name) \(.browser_download_url)"' ;;
  *) echo "usage: $0 create|upload|assets ..." >&2; exit 2 ;;
esac
