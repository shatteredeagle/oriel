#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# TestFlight upload of the iOS app (the GitHub release.yml job `ios testflight`; docs/ios/build-ios.md "TestFlight (CI)").
#   scripts/ci/ios-testflight.sh gate      write enabled=true|false to $GITHUB_OUTPUT (all secrets present?)
#   scripts/ci/ios-testflight.sh key       install the App Store Connect API key (0600, temp dir + ~/.private_keys)
#   scripts/ci/ios-testflight.sh build     configure (Xcode generator), archive, export an App Store .ipa
#   scripts/ci/ios-testflight.sh upload    upload the .ipa to App Store Connect (TestFlight) with the API key
#   scripts/ci/ios-testflight.sh clean     remove the key material (run in an always() step)
# Environment (secrets arrive only through it; no value is ever printed):
#   APPLE_TEAM_ID  APPLE_API_KEY_P8_BASE64  APPLE_API_KEY_ID  APPLE_API_ISSUER_ID
#   QT_IOS_DEVICE  Qt for iOS device kit root (default $HOME/Qt-ios/_ex/device)
#   QT_HOST        Qt for macOS, same version (default $QT_ROOT_DIR)
#   VERSION        release version X.Y.Z[-pre] (passed as -DABP_VERSION so the build has no +hash)
#   BUILD_NUMBER   unique build number (CI: github.run_number)
#   WORK           scratch dir (default $RUNNER_TEMP or /tmp)
#   DRY_RUN=1      print the commands instead of running them (local syntax/flow check, needs no secrets)
set -euo pipefail
cd "$(dirname "$0")/../.."

WORK="${WORK:-${RUNNER_TEMP:-/tmp}}/oriel-testflight"
BUILD="$WORK/build"
ARCHIVE="$WORK/oriel.xcarchive"
EXPORT="$WORK/export"
KEYDIR="$WORK/asc"
QT_IOS_DEVICE="${QT_IOS_DEVICE:-$HOME/Qt-ios/_ex/device}"
QT_HOST="${QT_HOST:-${QT_ROOT_DIR:-}}"

run() {
  if [ "${DRY_RUN:-}" = 1 ]; then printf '+'; printf ' %q' "$@"; printf '\n'; else "$@"; fi
}

have_all() {
  [ -n "${APPLE_TEAM_ID:-}" ] && [ -n "${APPLE_API_KEY_P8_BASE64:-}" ] && [ -n "${APPLE_API_KEY_ID:-}" ] && [ -n "${APPLE_API_ISSUER_ID:-}" ]
}

key_path() { printf '%s/AuthKey_%s.p8' "$KEYDIR" "$APPLE_API_KEY_ID"; }

cmd_gate() {
  if have_all; then
    echo "enabled=true" >> "${GITHUB_OUTPUT:-/dev/stdout}"
  else
    echo "enabled=false" >> "${GITHUB_OUTPUT:-/dev/stdout}"
    echo "::notice::TestFlight skipped: APPLE_TEAM_ID and the APPLE_API_* secrets are not all set (or this is not a tag push)."
  fi
}

cmd_key() {
  have_all || { echo "missing secrets" >&2; exit 1; }
  case "$APPLE_API_KEY_ID" in *[!A-Za-z0-9]*) echo "APPLE_API_KEY_ID has unexpected characters" >&2; exit 1;; esac
  umask 077
  mkdir -p "$KEYDIR" "$HOME/.private_keys"
  printf '%s' "$APPLE_API_KEY_P8_BASE64" | base64 --decode > "$(key_path)"
  chmod 600 "$(key_path)"
  # altool looks for AuthKey_<id>.p8 in ./private_keys, ~/private_keys, ~/.private_keys or API_PRIVATE_KEYS_DIR.
  cp "$(key_path)" "$HOME/.private_keys/AuthKey_$APPLE_API_KEY_ID.p8"
  chmod 600 "$HOME/.private_keys/AuthKey_$APPLE_API_KEY_ID.p8"
  grep -q 'BEGIN PRIVATE KEY' "$(key_path)" || { echo "the decoded API key is not a .p8 private key" >&2; exit 1; }
}

cmd_build() {
  have_all || { echo "missing secrets" >&2; exit 1; }
  [ -n "${BUILD_NUMBER:-}" ] || { echo "BUILD_NUMBER is required" >&2; exit 1; }
  [ -n "$QT_HOST" ] || { echo "QT_HOST (macOS Qt kit) is required" >&2; exit 1; }
  local abp=()
  if [ -n "${VERSION:-}" ]; then abp=("-DABP_VERSION=$VERSION" -DORIEL_RELEASE=ON); fi
  run "$QT_IOS_DEVICE/bin/qt-cmake" -S . -B "$BUILD" -G Xcode \
    -DQT_HOST_PATH="$QT_HOST" \
    -DCMAKE_OSX_ARCHITECTURES=arm64 \
    -DCMAKE_OSX_SYSROOT=iphoneos \
    -DORIEL_IOS_TEAM="$APPLE_TEAM_ID" \
    -DORIEL_IOS_BUILD_NUMBER="$BUILD_NUMBER" \
    -DABP_TTS=ON "${abp[@]}"
  # Automatic signing with cloud-managed certificates and profiles: the API key lets xcodebuild create them, so no
  # certificate or provisioning profile is stored anywhere.
  local auth=(-allowProvisioningUpdates
    -authenticationKeyPath "$(key_path)" -authenticationKeyID "$APPLE_API_KEY_ID" -authenticationKeyIssuerID "$APPLE_API_ISSUER_ID")
  run xcodebuild archive -project "$BUILD/oriel.xcodeproj" -scheme oriel -configuration Release \
    -sdk iphoneos -destination 'generic/platform=iOS' -archivePath "$ARCHIVE" "${auth[@]}" -quiet
  mkdir -p "$WORK"
  cat > "$WORK/ExportOptions.plist" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>method</key><string>app-store-connect</string>
    <key>destination</key><string>export</string>
    <key>teamID</key><string>$APPLE_TEAM_ID</string>
    <key>signingStyle</key><string>automatic</string>
    <key>uploadSymbols</key><true/>
    <key>manageAppVersionAndBuildNumber</key><false/>
</dict>
</plist>
EOF
  run xcodebuild -exportArchive -archivePath "$ARCHIVE" -exportPath "$EXPORT" \
    -exportOptionsPlist "$WORK/ExportOptions.plist" "${auth[@]}"
}

cmd_upload() {
  have_all || { echo "missing secrets" >&2; exit 1; }
  local ipa
  if [ "${DRY_RUN:-}" = 1 ]; then ipa="$EXPORT/oriel.ipa"; else
    ipa="$(find "$EXPORT" -name '*.ipa' | head -1)"
    [ -n "$ipa" ] || { echo "no .ipa was exported" >&2; exit 1; }
  fi
  run xcrun altool --upload-app -f "$ipa" -t ios --apiKey "$APPLE_API_KEY_ID" --apiIssuer "$APPLE_API_ISSUER_ID"
}

cmd_clean() {
  rm -rf "$KEYDIR"
  if [ -n "${APPLE_API_KEY_ID:-}" ]; then rm -f "$HOME/.private_keys/AuthKey_$APPLE_API_KEY_ID.p8"; fi
  rm -f "$WORK/ExportOptions.plist"
}

case "${1:-}" in
  gate) cmd_gate;;
  key) cmd_key;;
  build) cmd_build;;
  upload) cmd_upload;;
  clean) cmd_clean;;
  *) sed -n 3,9p "$0" >&2; exit 2;;
esac
