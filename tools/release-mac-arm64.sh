#!/usr/bin/env bash
# Builds the macOS Apple silicon archive of a release on a Mac reached over SSH and uploads it, with its .sha256, to
# that release. CI has no Apple silicon runner, so pc.yml only makes SMZ3-macos-intel.tar.gz.
#   SMZ3_MAC_HOST=user@mac tools/release-mac-arm64.sh v0.16.0
# Optional: SMZ3_MAC_WAKE (a command run first, e.g. one that wakes the Mac), SMZ3_MAC_WORK (local work folder),
# GH_TOKEN (gh's token for the upload). The sources are prepared here (they do not depend on the platform) and only
# the build runs on the Mac: static SDL2 and rustup in the home folder there, nothing system-wide.
set -euo pipefail
TAG="${1:?usage: release-mac-arm64.sh <tag>}"
HOST="${SMZ3_MAC_HOST:?set SMZ3_MAC_HOST to the Mac (user@host)}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
REPO="$(git -C "$ROOT" remote get-url origin | sed -E 's#^(git@[^:]+:|https://github.com/)##; s#\.git$##')"
ASSET=SMZ3-macos-arm64.tar.gz
WORK="${SMZ3_MAC_WORK:-$HOME/.cache/smz3-mac-arm64}/$TAG"
SDL=2.30.9

[ -n "${SMZ3_MAC_WAKE:-}" ] && sh -c "$SMZ3_MAC_WAKE"
git -C "$ROOT" fetch -q --tags origin
rm -rf "$WORK" && mkdir -p "$WORK/src"
git -C "$ROOT" archive "$TAG" | tar -x -C "$WORK/src"
cd "$WORK/src"
# The same vendor trees and commits as CI's macOS job
awk '/^  macos:/{on=1; next} on && /^  [a-z0-9_-]+:$/{exit} on' .github/workflows/pc.yml \
    | grep -E '^\s+git (clone|-C vendor/[A-Za-z0-9]+ checkout)' | sed 's/^\s*//' | sh
mkdir -p vendor/Lemuroid/lemuroid-app/src/main/assets/smz3
[ -f data/sm_rooms.json ] || cp "$ROOT/data/sm_rooms.json" data/   # tags before v0.17.1 have no room table of their own
python3 tools/prepare_assets.py >/dev/null
PATH="$(echo "$PATH" | tr ':' '\n' | grep -v cargo | paste -sd:)" tools/maprando/fetch.sh >/dev/null   # its cargo build is the Mac's job

rsync -a --delete "$WORK/src/" "$HOST:smz3-arm64-build/"
ssh "$HOST" "bash -lc 'set -e
export MACOSX_DEPLOYMENT_TARGET=11.0 SMZ3_VERSION=$TAG
[ -x ~/.cargo/bin/cargo ] || curl -sSf https://sh.rustup.rs | sh -s -- -y -q --profile minimal >/dev/null
export PATH=\$HOME/.cargo/bin:\$PATH
python3 -c \"import PIL\" 2>/dev/null || python3 -m pip install -q --user pillow
T=\$HOME/smz3-arm64-tmp; mkdir -p \$T
if [ ! -f \$T/sdl2/lib/libSDL2.a ] || [ \"\$(cat \$T/sdl2/target 2>/dev/null)\" != \"$SDL 11.0\" ]; then
    rm -rf \$T/sdl2 \$T/SDL2-$SDL
    curl -sL https://github.com/libsdl-org/SDL/releases/download/release-$SDL/SDL2-$SDL.tar.gz | tar xz -C \$T
    (cd \$T/SDL2-$SDL && ./configure -q --prefix=\$T/sdl2 --disable-shared --enable-static && make -s -j\$(sysctl -n hw.ncpu) install >/dev/null 2>&1)
    echo \"$SDL 11.0\" > \$T/sdl2/target
fi
export PATH=\$T/sdl2/bin:\$PATH
cd ~/smz3-arm64-build
./build-pc.sh > build.log 2>&1 || { tail -30 build.log; exit 1; }
if grep -q \"built for newer\" build.log; then echo \"objects built for a newer macOS than 11.0\"; exit 1; fi
file build/pc/smz3 | grep -q arm64
if otool -L build/pc/smz3 | grep -qi sdl; then echo \"SDL2 is linked dynamically\"; exit 1; fi
otool -l build/pc/smz3 | grep -A3 LC_BUILD_VERSION | grep -q \"minos 11.0\"
strings build/pc/smz3 | grep -q \"$TAG\"
rm -rf build/pc/sprites build/pc/maprando-data build/pc/maprando-pool
cp -r assets/sprites build/pc/sprites && cp -r build/maprando-data build/pc/maprando-data && cp -r assets/maprando build/pc/maprando-pool
tar czf ~/$ASSET -C build/pc smz3 sprites maprando-data maprando-pool'"
scp -q "$HOST:$ASSET" "$WORK/"
cd "$WORK"
sha256sum "$ASSET" > "$ASSET.sha256"
gh release upload "$TAG" -R "$REPO" --clobber "$ASSET" "$ASSET.sha256"
echo "uploaded $ASSET to $REPO $TAG"
