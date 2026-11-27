# Web build (Emscripten)

The PC app (`frontends/pc`) compiled to WebAssembly: the same C sources, snes9x, the generators, Map Rando, the tracker
and the online features, running in a browser tab. A server only hands out static files; optionally it also keeps each
player's saves so they follow their login to any browser.

## Build

Everything builds in Docker (`Dockerfile` here: emscripten/emsdk + Pillow + Rust 1.90.0 for Map Rando).

```
docker build -t smz3-build frontends/web
docker run --rm -v "$PWD":/src -w /src smz3-build python3 tools/prepare_assets.py      # as in CI
docker run --rm -v "$PWD":/src -w /src smz3-build tools/maprando/fetch.sh               # build/maprando-data
docker run --rm -v "$PWD":/src -w /src -e CARGO_HOME=/src/build/cargo-home smz3-build emmake make -C frontends/web -j8
```

Output: `build/web/{index.html,smz3.js,smz3.wasm,smz3.data}`. Serve them with the headers in `server/nginx.conf`
(threads need SharedArrayBuffer, which browsers allow only on a cross-origin isolated page: COOP/COEP).
`smz3.data` holds the community sprites and the Map Rando data (~100 MB; the first load is ~120 MB, cached after).

## What differs from the PC app

All in `#ifdef __EMSCRIPTEN__` blocks or new files; the PC build is unchanged.

- `pre.js` (new): the app's store lives in IndexedDB (IDBFS), synced every 5 s and when the tab is hidden. ROMs the
  player picks ("Add ROMs" or drag and drop) go to `/incoming`.
- `pc_main.c`: the menu loop takes files from `/incoming` like a dropped file; mouse positions are scaled for high-DPI
  canvases (the renderer's output size differs from the window size there).
- `pc_settings.c`: Browse opens the browser's file picker.
- `pc_online.c`, `pc_sync.c`: HTTP goes through `web_http.c` (a synchronous XMLHttpRequest on the worker thread that
  makes the request) instead of running curl. Requests to `smz3-universe.duckdns.org` and `romm.cidwel.com` go to
  `/net/<host>/...` on the page's own server, which forwards them (`server/nginx.conf`, only those two hosts): those
  servers send no CORS headers, so a page on another origin can't call them directly.
- F5 (save state) doesn't reload the page.
- Sound: SDL's browser backend allows only one output device, and the app opens three (menu music, menu sounds, the
  game), so the game was silent. `web_audio.c` (pulled in with `-include web_audio.h`) gives the app any number of
  devices and mixes them into one real device.
- `server/nginx.conf` makes browsers revalidate `smz3.js`/`.wasm`/`.data`: a cached old `smz3.js` with a new `.wasm`
  crashes at start.

## Map Rando on wasm32: `patches/maprando-wasm32.patch`

wasm32 has a 32-bit `usize`; Map Rando assumed 64 bits. `tools/maprando/fetch.sh` applies the patch after
`maprando-device.patch`. Output on 64-bit hosts is unchanged.

- `maprando-game`: `WeaponMask` is `u64` instead of `usize`. There are more than 32 weapons, so on 32 bits the enemy
  vulnerability masks were cut off. The logic then thought some enemies couldn't be hurt by weapons that do hurt them,
  which changed item placement. This is the one that mattered.
- RNG seeding copies 8 bytes (`(seed as u64).to_le_bytes()`; on 32 bits `copy_from_slice` panicked, 4 vs 8 bytes).
- `gen_range` over `usize` draws as `u64`, so the generator consumes the same random numbers as on 64 bits.
- `core/maprando/src/lib.rs`: the same 8-byte fix in `hub_of`, plus `randomization_with` (hidden), used by
  `examples/parity.rs`.

Rust is built for `wasm32-unknown-emscripten` with std rebuilt with atomics (`RUSTC_BOOTSTRAP=1 -Zbuild-std`,
`+atomics,+bulk-memory,+mutable-globals`) and linked with em++; `-sNO_DISABLE_EXCEPTION_CATCHING` so `catch_unwind` works.

## Parity with the PC app (checked 2026-11-26)

Same seeds, Linux PC build vs this build (as `make -C frontends/web build/web/smz3-node.js`, the same program for Node):

- the app's `gen` command: 72/72 byte-identical ROMs (SMZ3 / SM / Z3 x Cozy / Original / Custom x 8 seeds);
- Map Rando full ROMs: 20/20 identical (4 presets x 5 seeds, real ROM), native vs wasm32 (`core/maprando/examples/parity.rs`);
- Map Rando item and map logic: 120/120 identical.

Before the patch, Map Rando seeds differed from the PC app's.

## Optional: saves that follow a login (`server/`)

`server/save-server.js` (plain Node, no dependencies) keeps each player's store in `saves/<email>/`. It knows who is
asking only from Cloudflare Access: the signed `Cf-Access-Jwt-Assertion` header, checked against the team's public keys
and the application's audience tag. Without a valid token every call is 401, and the page keeps saves in the browser as
before.

- The page (`pre.js`) asks `/api/me`. When signed in it uses one IndexedDB store per login. Before the app starts it
  takes the files that changed on the server, then sends changes every 5 s. A file changed in two browsers since their
  last sync: the newer wins.
- Not sent: `tmp/`, `derived/`, the app's copies of the bundled sprites.
- `server/docker-compose.yml` + `.env.example`: nginx + the save server. `BASE_ROMS` (optional) is a folder with the two
  base ROMs that a private deployment for people who own the games can hand to every browser. Without it the page asks for
  the ROMs as the PC app does.

## Not checked

Gamepads (SDL uses the browser's Gamepad API), finishing a ladder or daily run in the browser, RomM sign-in with a link
code. Tested in Chromium-based browsers.
