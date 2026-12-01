#!/bin/sh
# Builds coopsim (tools/coop/regress/README.md) against the Linux PC build's objects: make -C frontends/pc first.
set -e
ROOT=$(cd "$(dirname "$0")/../../.." && pwd)
OUT=${1:-$ROOT/build/coop-regress}
O=$ROOT/build/pc/o
mkdir -p "$OUT"
cc -O1 -g -std=gnu11 -w -c "$ROOT/tools/coop/regress/coopsim.c" -o "$OUT/coopsim.o" $(sdl2-config --cflags) \
    -I"$ROOT/frontends/pc" -I"$ROOT/core" -I"$ROOT/core/ui" -I"$ROOT/core/z3gen" -I"$ROOT/core/gen" -I"$ROOT/core/common" -I"$ROOT/core/coop" -I"$ROOT/core/net"
cc "$OUT/coopsim.o" $(ls "$O"/*.o | grep -v '/pc_main\.o$') "$ROOT/build/pc/libsnes9x.a" $(ls "$ROOT"/build/maprando-target/release/libsmz3_maprando.a 2>/dev/null) \
    -o "$OUT/coopsim" $(sdl2-config --libs) -lm -lstdc++ -ldl -lpthread
echo "$OUT/coopsim"
