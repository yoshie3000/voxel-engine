#!/bin/bash
# usage: make.sh SRCDIR DEPSDIR ; builds stall_probe next to this script (its only output)
set -e
cd "$(dirname "$0")"
S="$1"; D="$2"; mkdir -p o
export S D
cc1() { cc -O3 -DZSTD_DISABLE_ASM -c "$1" -o "o/$(basename "$1").o"; }
cx1() { c++ -std=c++17 -O3 -w -I"$S/src" -I"$S/external" -I"$S/external/stb" -I"$D/glm-src" -I"$D/zstd-src/lib" -c "$1" -o "o/$(basename "$1").o"; }
export -f cc1 cx1
printf '%s\0' "$D"/zstd-src/lib/{common,compress,decompress}/*.c | xargs -0 -P 8 -I{} bash -c 'cc1 "$1"' _ {}
{ for f in "$S"/src/world/*.cpp; do printf '%s\0' "$f"; done; printf '%s\0' "$S/src/core/Noise.cpp" "$S/tests/stb_image_impl.cpp" stall_probe.cpp; } | xargs -0 -P 8 -I{} bash -c 'cx1 "$1"' _ {}
c++ o/*.o -o stall_probe -lpthread
