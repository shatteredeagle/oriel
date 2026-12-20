#!/bin/sh
# SPDX-License-Identifier: MIT
# Install and launch the simulator build, then screenshot it:  scripts/ios/sim-run.sh [shot-name] [extra simctl launch args...]
# Env: SIM (device name or udid, default "iPhone 17"), APP (default ~/oriel-build-ios-sim/Debug-iphonesimulator/oriel.app)
set -eu
SIM="${SIM:-iPhone 17}"
APP="${APP:-$HOME/oriel-build-ios-sim/Debug-iphonesimulator/oriel.app}"
SHOT="${1:-shot}"
mkdir -p "$HOME/ios-shots"
xcrun simctl boot "$SIM" 2>/dev/null || true
xcrun simctl bootstatus "$SIM" -b >/dev/null
xcrun simctl terminate "$SIM" org.oriel.client 2>/dev/null || true
xcrun simctl install "$SIM" "$APP"
rm -f /tmp/oriel-sim.out /tmp/oriel-sim.err
xcrun simctl launch --stdout=/tmp/oriel-sim.out --stderr=/tmp/oriel-sim.err "$SIM" org.oriel.client
sleep "${WAIT:-8}"
xcrun simctl io "$SIM" screenshot "$HOME/ios-shots/$SHOT.png"
