#!/usr/bin/env bash
# Builds the vendored snes9x_3ds (with the SMZ3 run menu and offline generator from core/) in the devkitARM image.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")" && pwd)"
cd "$ROOT/vendor/snes9x_3ds"
git submodule update --init --depth 1
if [ -f "$ROOT/patches/snes9x_3ds-smz3.patch" ] && ! grep -q smz3run Makefile; then
    git apply "$ROOT/patches/snes9x_3ds-smz3.patch"
fi
# the shared C core is copied next to the emulator sources (tests and CLIs stay out)
rm -rf source/smz3 source/smz3_*.[ch] source/sm_*.[ch] source/z3_*.[ch] && mkdir -p romfs/smz3/ips
for f in smz3_generate smz3_fill smz3_world smz3_world_gen smz3_rng smz3_patch smz3_rom smz3_text smz3_sprite smz3_hints smz3_itemopts smz3_plando smz3_md5 smz3_romsetup smz3_romderived smz3_dungeonmaps smz3_goalicons; do
    cp "$ROOT/core/gen/$f.c" source/
done
cp "$ROOT"/core/gen/smz3_*.h source/
for f in smz3_state smz3_locations smz3_inventory; do cp "$ROOT/core/$f.c" source/; done
# the save state converter between this emulator and the libretro core (core/state)
cp "$ROOT"/core/state/smz3_statecvt.[ch] source/
# the Super Metroid generator (core/smgen), flat beside the rest: its one relative include is made plain
cp "$ROOT"/core/smgen/sm_*.[ch] source/
# the BPS reader for the Map Rando seeds the server sends (core/common)
cp "$ROOT"/core/common/smz3_bps.[ch] source/
# the MP3 decoder and the menu music (smz3music.cpp)
cp "$ROOT"/core/common/dr_mp3.h source/
cp "$ROOT"/assets/music/smz3_intro.mp3 romfs/smz3/
# the Map Rando seeds the game comes with (tools/maprando/make_pool.py), for when the console is offline
rm -rf romfs/smz3/maprando && cp -r "$ROOT"/assets/maprando romfs/smz3/maprando
sed -i 's#"../gen/smz3_rng.h"#"smz3_rng.h"#' source/sm_fill.h
python3 "$ROOT"/tools/gen_sm_ips_c.py "$ROOT"/patches/sm_randomizer.ips source/sm_ips_data.c
# and the A Link to the Past one (core/z3gen), its includes already plain
cp "$ROOT"/core/z3gen/z3_*.[ch] source/
python3 "$ROOT"/tools/z3/gen_z3_ips_c.py "$ROOT"/patches/z3_base.ips source/z3_ips_data.c
cp "$ROOT"/core/smz3_*.h source/
# the release tag on the top screen: the tag CI builds, else the newest tag here
VER="${GITHUB_REF_NAME:-}"; [[ "$VER" == v* ]] || VER="$(git -c safe.directory="*" -C "$ROOT" describe --tags --abbrev=0 2>/dev/null || echo dev)"
sed -i "s/#define SMZ3_VERSION \"dev\"/#define SMZ3_VERSION \"$VER\"/" source/smz3_version.h
for f in smz3_ui smz3_ui_opts smz3_run smz3_host smz3_preview smz3_tracker smz3_goal smz3_daily smz3_race smz3_proof smz3_runlogic smz3_discovery smz3_shortcuts smz3_counters smz3_rewind smz3_sm smz3_z3 smz3_smmap smz3_json smz3_romm smz3_sync smz3_route smz3_wgnotice smz3_cave; do cp "$ROOT/core/ui/$f.c" source/; done
cp "$ROOT"/core/ui/smz3_*.h source/
cp "$ROOT"/core/net/smz3_ws.[ch] source/
# online co-op: the shared progress and the partners' puppets (core/coop)
cp "$ROOT"/core/coop/smz3_coop*.[ch] source/
cp "$ROOT"/vendor/Lemuroid/lemuroid-app/src/main/assets/smz3/ips/*.ips romfs/smz3/ips/
python3 "$ROOT"/tools/gen_3ds_assets.py "$ROOT"/vendor/Lemuroid/lemuroid-app/src/main/assets/smz3 source/smz3_mapdata.c romfs/smz3
python3 "$ROOT"/tools/gen_pc_logo.py "$ROOT"/assets/logo.png romfs/smz3/logo.pv 22
python3 "$ROOT"/tools/gen_pc_logo.py "$ROOT"/assets/logo.png romfs/smz3/logo_big.pv 80   # the game carousel's card
python3 "$ROOT"/tools/gen_flags.py --pv romfs/smz3/flags
# the certificate authorities the self-update checks GitHub against (the console has no store of its own)
cp /etc/ssl/certs/ca-certificates.crt romfs/smz3/cacert.pem
# the community sprites ship in the app; the SD card's 3ds/SMZ3/sprites can still add or replace one
rm -rf romfs/smz3/sprites && cp -r "$ROOT"/assets/sprites romfs/smz3/sprites
# their names in one file: listing 1,250 romfs entries one by one took seconds at every start
for k in link samus; do (cd romfs/smz3/sprites/$k && ls -1 | sed -n 's/\.rdc$//p') > romfs/smz3/sprites/$k.list; done
# the app's icon on the HOME menu is the Thor's launcher icon, cut from the logo as tools/gen_app_icon.py does
python3 -c 'import sys; from PIL import Image; Image.open(sys.argv[1]).convert("RGB").crop((90, 90, 934, 934)).resize((48, 48), Image.LANCZOS).save(sys.argv[2])' \
    "$ROOT"/assets/logo.png resources/icon.png
# the CIA's HOME menu banner (tools/gen_3ds_banner.py) and its title version, taken from the release tag
cp "$ROOT"/assets/3ds/banner.bnr resources/banner.bnr
IFS=. read -r MAJ MIN MIC <<< "$(echo "${VER#v}" | grep -E '^[0-9]+\.[0-9]+\.[0-9]+$' || echo 0.0.0)"
# a local build is ahead of the last tag: the HOME menu keeps a title's name and icon until its version changes
[[ "${GITHUB_REF_NAME:-}" == v* ]] || MIC=$((MIC < 15 ? MIC + 1 : 15))
sed -i -E "s/^(APP_VERSION_MAJOR = ).*/\1$MAJ/; s/^(APP_VERSION_MINOR = ).*/\1$MIN/; s/^(APP_VERSION_MICRO = ).*/\1$MIC/" resources/AppInfo
# Map Rando's generator (core/maprando), when its data is fetched (tools/maprando/fetch.sh): Rust's tier-3 3DS target with
# its std built here, and zstd's C through devkitARM's gcc, copied out of the image once
rm -rf smz3mr romfs/smz3/maprando-data
if [ -d "$ROOT/build/maprando-data/rust" ] && command -v cargo > /dev/null; then
    dka="$ROOT/build/devkitARM"
    if [ ! -x "$dka/bin/arm-none-eabi-gcc" ]; then
        id=$(docker create devkitpro/devkitarm:latest) && docker cp "$id:/opt/devkitpro/devkitARM" "$dka" && docker rm "$id" > /dev/null
    fi
    # no build carries the builder's folders: the home, cargo's registry, rustup's toolchains and the repo, in the
    # paths Rust keeps for panics and in zstd's __FILE__
    cargo_home="${CARGO_HOME:-$HOME/.cargo}" rustup_home="${RUSTUP_HOME:-$HOME/.rustup}" rf="" cf=""
    for m in "$HOME=~" "$cargo_home=/cargo" "$rustup_home=/rustup" "$ROOT=/smz3"; do
        rf="$rf --remap-path-prefix=$m"; cf="$cf -ffile-prefix-map=$m"
    done
    # zstd's legacy decoders want uint32_t to be unsigned int, which newlib's ARM headers make unsigned long
    cc="$ROOT/build/cc-3ds"
    printf '#!/bin/sh\nexec "%s/bin/arm-none-eabi-gcc" "$@" -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft -std=gnu11 -Wno-incompatible-pointer-types -U__UINT32_TYPE__ "-D__UINT32_TYPE__=unsigned int" -U__INT32_TYPE__ -D__INT32_TYPE__=int%s\n' "$dka" "$cf" > "$cc"
    chmod +x "$cc"
    (cd "$ROOT/core/maprando" && rustup component add rust-src > /dev/null 2>&1
     CC_armv6k_nintendo_3ds="$cc" AR_armv6k_nintendo_3ds="$dka/bin/arm-none-eabi-ar" RUSTC_BOOTSTRAP=1 RUSTFLAGS="${RUSTFLAGS:-}$rf" \
         cargo build --release --lib -Z build-std=std,panic_abort --target armv6k-nintendo-3ds --target-dir "$ROOT/build/maprando-3ds")
    mkdir -p smz3mr/lib && cp "$ROOT/build/maprando-3ds/armv6k-nintendo-3ds/release/libsmz3_maprando.a" smz3mr/lib/
    cp "$ROOT/core/maprando/smz3_maprando.h" source/
    # the packed data reads without sm-json-data's 11 MB of JSON
    mkdir -p romfs/smz3/maprando-data
    (cd "$ROOT/build/maprando-data" && tar cf - --exclude=./sm-json-data .) | tar xf - -C romfs/smz3/maprando-data
fi
docker run --rm -v "$PWD":/src -w /src devkitpro/devkitarm:latest \
    sh -c "make 3dsx -j$(nproc) && make cia -j$(nproc)"   # one after the other: each target is its own sub-make over the same objects
mkdir -p ../../build && cp output/src.3dsx ../../build/snes9x_3ds.3dsx && cp output/src.cia ../../build/snes9x_3ds.cia
