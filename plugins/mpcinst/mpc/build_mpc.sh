#!/bin/bash
# Build the OpenBeatz MPC instruments (inMusic MPC Plugin SDK format).
# SPDX-License-Identifier: AGPL-3.0-or-later
#
#   MPC_SDK=/path/to/mpc-plugin-builder-sdk  plugins/mpcinst/mpc/build_mpc.sh [OUT_DIR] [Plugin ...]
#
# Needs g++ (native test build) and Zig (pip install ziglang; ZIG="python3 -m ziglang" or zig on PATH).
# arm64 for Cortex-A53 (plain ARMv8.0, runs on every 64-bit MPC incl. the Sample), arm32 for the older MPCs;
# glibc 2.31 and static libc++, as the SDK does. NATIVE=0 skips the native build.
# Output: OUT_DIR/OpenBeatz - VST - <Name>/{plugin.json, README.txt, VST/<slug>-arm32.so, VST/<slug>-arm64.so}
#         OUT_DIR/native/<slug>.so for the test host.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
SDK="${MPC_SDK:?set MPC_SDK to the mpc-plugin-builder-sdk folder}"
OUT="${1:-$HERE/build}"; shift || true
PLUGINS=("$@")
if [ ${#PLUGINS[@]} -eq 0 ]; then for d in "$HERE"/OB*/; do PLUGINS+=("$(basename "$d")"); done; fi
mkdir -p "$OUT/native"
MAP="$OUT/exports.map"; echo '{ global: VSTPluginMain; local: *; };' > "$MAP"
ZIG=${ZIG:-zig}
# clang: no destructors for static objects. The engines keep their preset lists in function statics; zig's toolchain
# runs their destructors at the app's exit, after the plugin file is unloaded (a crash on quit).
ZFLAGS=(-fno-c++-static-destructors)
ENGINE="$HERE/../engine"
COMMON=(-std=gnu++17 -O2 -fPIC -shared -fvisibility=hidden -fvisibility-inlines-hidden -ffunction-sections -fdata-sections
        -Wall -Wextra -Wno-unused-parameter -I"$SDK/framework" -I"$ENGINE" -Wl,--gc-sections -Wl,--version-script="$MAP")
for P in "${PLUGINS[@]}"; do
  J="$HERE/$P/plugin.json"
  NAME=$(python3 -c "import json,sys;print(json.load(open(sys.argv[1]))['name'])" "$J")
  SLUG=$(echo "$NAME" | tr 'A-Z ' 'a-z-')
  DIR="$OUT/OpenBeatz - VST - $NAME"
  SRC=("$HERE/$P"/src/*.cpp)
  rm -rf "$DIR"; mkdir -p "$DIR/VST"
  echo "== $NAME"
  [ "${NATIVE:-1}" = 1 ] && g++ "${COMMON[@]}" -static-libstdc++ -static-libgcc -o "$OUT/native/$SLUG.so" "${SRC[@]}" &
  $ZIG c++ -target aarch64-linux-gnu.2.31 -mcpu=cortex_a53 "${ZFLAGS[@]}" "${COMMON[@]}" -Wl,-s -o "$DIR/VST/$SLUG-arm64.so" "${SRC[@]}" &
  $ZIG c++ -target arm-linux-gnueabihf.2.31 -mcpu=cortex_a17 "${ZFLAGS[@]}" "${COMMON[@]}" -Wl,-s -o "$DIR/VST/$SLUG-arm32.so" "${SRC[@]}" &
  wait
  cp "$J" "$DIR/plugin.json"
  V=$(python3 -c "import json,sys;v=json.load(open(sys.argv[1]))['version'].split('.');print('.'.join((v+['0']*4)[:4]))" "$J")
  printf '<?xml version="1.0" encoding="utf-8"?>\n<plugincontent version="1.0">\n    <version>%s</version>\n</plugincontent>\n' "$V" > "$DIR/version.xml"
  cp "$HERE/../README-MPC.txt" "$DIR/README.txt" 2>/dev/null || true
done
echo "built into $OUT"
