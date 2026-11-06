#!/bin/bash
# Makes the iPad Xcode project for OpenBeatz Mono and opens it in Xcode.
# Run from anywhere:  plugins/mono/ios/open-in-xcode.sh
# Then in Xcode: pick the "OpenBeatzMono_Standalone" scheme and your iPad, and press Run.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
SRC="$HERE/.."
OUT="$SRC/../../build/mono-ios"

# Your Apple team id, if Xcode already knows it (otherwise pick the team in Xcode's Signing tab).
TEAM="${OBZ_TEAM_ID:-$(defaults read com.apple.dt.Xcode IDEProvisioningTeamByIdentifier 2>/dev/null | grep -m1 -o 'teamID = [A-Z0-9]*' | awk '{print $3}' || true)}"

cmake -S "$SRC" -B "$OUT" -G Xcode \
    -DCMAKE_SYSTEM_NAME=iOS \
    -DCMAKE_OSX_DEPLOYMENT_TARGET=15.0 \
    -DOBZ_TEAM_ID="$TEAM"

[ "${OBZ_NO_OPEN:-0}" = "1" ] || open "$OUT/OpenBeatzMono.xcodeproj"
