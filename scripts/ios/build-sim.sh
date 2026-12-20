#!/bin/sh
# SPDX-License-Identifier: MIT
# Configure and build Oriel for the iOS Simulator (arm64) with the Xcode generator.
#   scripts/ios/build-sim.sh [build-dir]      default: ~/oriel-build-ios-sim
# Environment:
#   QT_IOS_SIM   Qt for iOS simulator kit      (default ~/Qt/6.12.1-ios-sim; scripts/ios/fetch-qt-ios.py makes it)
#   QT_HOST      Qt for macOS, same version    (default ~/Qt/6.12.1/macos; aqt install-qt mac desktop 6.12.1 clang_64)
#   CONFIG       Debug (default) or Release
#   EXTRA        more cmake arguments, e.g. EXTRA="-DABP_DEV_TOKEN=ON -DORIEL_CARPLAY=ON"
# Output: <build-dir>/<CONFIG>-iphonesimulator/oriel.app
set -eu
export PATH="/opt/homebrew/bin:$PATH"
HERE="$(cd "$(dirname "$0")/../.." && pwd)"
BUILD="${1:-$HOME/oriel-build-ios-sim}"
QT_IOS_SIM="${QT_IOS_SIM:-$HOME/Qt/6.12.1-ios-sim}"
QT_HOST="${QT_HOST:-$HOME/Qt/6.12.1/macos}"
CONFIG="${CONFIG:-Debug}"

"$QT_IOS_SIM/bin/qt-cmake" -S "$HERE" -B "$BUILD" -G Xcode \
    -DQT_HOST_PATH="$QT_HOST" \
    -DCMAKE_OSX_ARCHITECTURES=arm64 \
    -DCMAKE_OSX_SYSROOT=iphonesimulator \
    -DABP_TTS=ON ${EXTRA:-}
nice -n 10 cmake --build "$BUILD" --config "$CONFIG" -- -sdk iphonesimulator -destination 'generic/platform=iOS Simulator' -quiet
echo "built: $BUILD/$CONFIG-iphonesimulator/oriel.app"
