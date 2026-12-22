#!/bin/bash
# Build the OB Palette MPC plugins (inMusic MPC Plugin SDK format) with the Ubuntu cross compilers.
# SPDX-License-Identifier: AGPL-3.0-or-later
#
#   MPC_SDK=/path/to/mpc-plugin-builder-sdk  plugins/palette/mpc/build_mpc.sh [OUT_DIR] [Plugin ...]
#
# Needs: g++ (native test build) and Zig (pip install ziglang; set ZIG="python3 -m ziglang" or put zig on PATH).
# arm64 is built for Cortex-A53 (plain ARMv8.0: also runs on A55/A76). The ARM builds pin glibc 2.31 and link libc++ statically, the same targets the SDK uses, so the
# libraries load on every supported MPC. Uses only the SDK's framework headers.
# Output: OUT_DIR/OpenBeatz - VST - <Name>/{plugin.json, VST/<slug>-arm32.so, VST/<slug>-arm64.so}
#         OUT_DIR/native/<slug>.so for the local test host.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
SDK="${MPC_SDK:?set MPC_SDK to the mpc-plugin-builder-sdk folder}"
OUT="${1:-$HERE/build}"; shift || true
PLUGINS=("$@"); [ ${#PLUGINS[@]} -eq 0 ] && PLUGINS=(OBPalette)
mkdir -p "$OUT/native"
MAP="$OUT/exports.map"; echo '{ global: VSTPluginMain; local: *; };' > "$MAP"
ZIG=${ZIG:-zig}
COMMON=(-std=c++17 -O2 -fPIC -shared -fvisibility=hidden -fvisibility-inlines-hidden -ffunction-sections -fdata-sections
        -Wall -Wextra -I"$SDK/framework" -Wl,--gc-sections -Wl,--version-script="$MAP")
for P in "${PLUGINS[@]}"; do
  J="$HERE/$P/plugin.json"
  NAME=$(python3 -c "import json,sys;print(json.load(open(sys.argv[1]))['name'])" "$J")
  SLUG=$(echo "$NAME" | tr 'A-Z ' 'a-z-')
  DIR="$OUT/OpenBeatz - VST - $NAME"
  rm -rf "$DIR"; mkdir -p "$DIR/VST"
  echo "== $NAME"
  g++ "${COMMON[@]}" -static-libstdc++ -static-libgcc -o "$OUT/native/$SLUG.so" "$HERE/$P"/src/*.cpp &
  # no static destructors: zig-built plugins crashed on dlclose (MPC unloads plugins) with function-static vectors
  ZIGFLAGS=(-fno-c++-static-destructors)
  $ZIG c++ -target aarch64-linux-gnu.2.31 -mcpu=cortex_a53 "${COMMON[@]}" "${ZIGFLAGS[@]}" -Wl,-s -o "$DIR/VST/$SLUG-arm64.so" "$HERE/$P"/src/*.cpp &
  $ZIG c++ -target arm-linux-gnueabihf.2.31 -mcpu=cortex_a17 "${COMMON[@]}" "${ZIGFLAGS[@]}" -Wl,-s -o "$DIR/VST/$SLUG-arm32.so" "$HERE/$P"/src/*.cpp &
  wait
  cp "$J" "$DIR/plugin.json"
  cp "$HERE/../README-MPC.txt" "$DIR/README.txt" 2>/dev/null || true
done
echo "built into $OUT"
