#!/bin/sh
# SPDX-License-Identifier: MIT
# Simulator smoke run against a real server with the dev build (-DABP_DEV_TOKEN=ON): logs in through the real login path
# (Keychain write), browses, plays a book for a few seconds, takes screenshots of several pages into ~/ios-shots/<name>/.
#   SERVER=http://host:13378 USER_NAME=name PASS_FILE=~/pw BOOK=<id> SERIES="Name" EBOOK=<id> scripts/ios/sim-smoke.sh [name]
set -eu
NAME="${1:-smoke}"
OUT="/tmp/oriel-shots-$NAME"
rm -rf "$OUT"; mkdir -p "$OUT"
export SIMCTL_CHILD_ABP_DEV_LOGIN_URL="$SERVER" SIMCTL_CHILD_ABP_DEV_LOGIN_USER="$USER_NAME" SIMCTL_CHILD_ABP_DEV_LOGIN_PASS_FILE="$PASS_FILE"
export SIMCTL_CHILD_ABP_DEV_PLAY="$BOOK" SIMCTL_CHILD_ABP_DEV_PLAY_SECS="${PLAY_SECS:-18}"
export SIMCTL_CHILD_ABP_DEV_SHOT="$OUT" SIMCTL_CHILD_ABP_DEV_SHOT_LIBRARY_S=9 SIMCTL_CHILD_ABP_DEV_SHOT_PLAYING_S=14
export SIMCTL_CHILD_ABP_DEV_SHOT_PAGES="${PAGES:-closeplayer,home,library,series:$SERIES,back,downloads,settings${EBOOK:+,ebook:$EBOOK,reader}}"
export SIMCTL_CHILD_ABP_DEV_LOG="$OUT/app.log"
export APP="${APP:-$HOME/oriel-build-ios-dev/Debug-iphonesimulator/oriel.app}"
WAIT="${WAIT:-48}" "$(dirname "$0")/sim-run.sh" "$NAME-final"
ls "$OUT"
