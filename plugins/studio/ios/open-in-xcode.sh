#!/bin/bash
# Makes the iPad Xcode project for OpenBeatz Studio and opens it in Xcode.
# Run from anywhere:  plugins/studio/ios/open-in-xcode.sh
# Then in Xcode: pick the "OpenBeatzStudio" scheme and your iPad, and press Run.
# A free Apple account allows 3 apps on the iPad: to reuse the slot of an app you took off, pass its
# id, e.g.  OBZ_BUNDLE_ID=com.openbeatz.penta plugins/studio/ios/open-in-xcode.sh
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
SRC="$HERE/.."
OUT="$SRC/../../build/studio-ios"

TEAM="${OBZ_TEAM_ID:-$(defaults read com.apple.dt.Xcode IDEProvisioningTeamByIdentifier 2>/dev/null | grep -m1 -o 'teamID = [A-Z0-9]*' | awk '{print $3}' || true)}"

cmake -S "$SRC" -B "$OUT" -G Xcode ${OBZ_JUCE_DIR:+-DOBZ_JUCE_DIR="$OBZ_JUCE_DIR"} \
    -DCMAKE_SYSTEM_NAME=iOS \
    -DCMAKE_OSX_DEPLOYMENT_TARGET=15.0 \
    -DOBZ_TEAM_ID="$TEAM" ${OBZ_BUNDLE_ID:+-DOBZ_BUNDLE_ID="$OBZ_BUNDLE_ID"}

[ "${OBZ_NO_OPEN:-0}" = "1" ] || open "$OUT/OpenBeatzStudio.xcodeproj"
