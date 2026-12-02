# Plan: co-op partners drawn by the frontend, and more shared world state

Status: plan. Follows `docs/PLAN_COOP.md` (co-op as released in v0.17.0) and `docs/coop/S3_PUPPET_B.md` (the ROM puppet).

## Why

Today a partner is drawn by the ROM (`tools/coop/puppet.asm`, fed by `smz_pose_apply`). The SNES has no free sprite
palette and no free sprite VRAM cell (S3, Verdict and §2), so the ROM puppet:

- uses the local player's palette 7 and the local ROM's Link sheet: every partner looks like you;
- draws one partner a frame, so two or three partners in one place take turns (flicker);
- hides while a follower walks with you.

ALttPO (bsnes-as) shows each player with their own sprite and tunic colour, a name label, and syncs on-screen state
that the save block does not hold: lifted bushes and rocks, cut grass, dug spots, pushed graves, lit torches, the other
players' bombs, arrows, rod shots and Somaria blocks, and the sound effects of players on the same screen. It has a
race mode (players visible, nothing shared).

This plan gets all of that, on PC, browser, Android and 3DS, without giving up what co-op already has (small keys,
shared rupees, live opening of chests and doors, late join, map marks, four platforms). Not copied: hurting partners
with bombs (PvP), which works against a shared randomizer run.

Scope: ALttP Randomizer co-op rooms only (`GAMES = {z3:true}`, `server/ladder/coop.js:39`), as today.

## Phase 0. 3DS fast channel (bug)

The 3DS client opens `/api/coop/ws?room=<code>&seat=<n>` (`patches/snes9x_3ds-smz3.patch:1440`, `source/smz3coop.cpp`
`fastLoop`), but the relay only accepts `?token=` (`server/ladder/coopws.js:52-54`) and answers 403. So 3DS players
never send or receive poses: no partners in a 3DS game and the 3DS player is never drawn in the others'. The v0.17.0
notes say they are.

- Fix: keep the room token the 3DS race thread already gets for `/api/coop/` calls and open
  `/api/coop/ws?token=<token>`, as PC (`frontends/pc/pc_coop.c` `fast_step`) and Android (`smz3_jni.c` `fast_loop`) do.
- The latency probe at patch line 3670 (`&echo=1`) has the same URL shape: give it the token too, or drop it if it is
  a leftover.
- Release note under Fixes.

### 0.2 Work RAM layout of the private block

The co-op block is `$7F7700-$7F7BFF` (`PrivateBlockWRAM`, `$500` bytes, S3 §4). Today the overworld cell list
`OW_CELLS` (`$7F7800`, up to `OW_MAX = 0x200` words, so up to `$7F7BFF`, `smz3_coop.c:26-27`) overlaps the world map
heads (`MAP_HEADS`, `$7F7900`, `smz3_coop.c:373`, and its scratch `$7F7920-$7F7925` in `map_partners.asm`): a list of
more than 128 cells writes over the heads. New layout, which also makes room for this plan:

| Range | Use |
|-------|-----|
| `$7F7800-$7F7A9F` | `OW_CELLS`, `OW_MAX = 0x150` words. `ow_cells` today keeps cells within 32 px of the screen (`smz3_coop.c:405`); it changes to 16 px. The camera is not aligned to 16 px, so a cell's x falls in an open span of 304 px (at most 19 columns) and its y in one of 272 px (at most 17 rows): 323 cells at most |
| `$7F7AA0-$7F7AC5` | map heads and their scratch (moved from `$7F7900`; `map_partners.asm` and `MAP_HEADS` follow) |
| `$7F7AD0-$7F7AE0` | sound ring (1.4) |
| `$7F7AF0-$7F7AFF` | torch command (3.2) |
| `$7F7B00-$7F7B7F` | OAM Y bytes before the ancillae run (1.3) |
| `$7F7B80-$7F7B8F` | OAM entries the ancillae changed, one bit each (1.3) |
| `$7F7B90` | "a partner is near": the host sets it, the ancilla hook runs only then (1.3) |

## Phase 1. Protocol

All players in a room run the same app version (rooms check it), so the message format can change freely.

### 1.1 Fast channel messages

Every message starts with a kind byte. The relay is unchanged except for its size cap.

| Kind | Content | When |
|------|---------|------|
| 1 pose | today's message (`smz3_coop_pose.h`), plus mail (`$7EF35B`), gloves (`$7EF354`), sword (`$7EF359`), shield (`$7EF35A`), bunny (`$56`), camera (`$E2`, `$E8`) | every 50 ms (`SMZ_POSE_MS`) |
| 2 objects | the OAM entries the partner's ancillae drew this frame (1.3), each: screen x (9 bits), y, char, attributes, size | every 50 ms while any are drawn, and one empty message when they stop |
| 3 cells | overworld map16 cells changed in the current area: area, then up to 16 × (position word, value word) | on change |
| 4 torches | room, the room's torches this player lit (16-bit mask, t = 0-15) and their timers (`$04F0 + t`, 16 bytes) | every 250 ms in a room with a torch lit by this player, and once when the last one goes out |
| 5 sound | up to 4 sound effects the partner's game played, each (port, id) (1.4) | on change |

- Relay (`server/ladder/coopws.js`): `MAX_MSG` 64 → 124. The relay forwards a message with the sender's seat byte in
  front and `frame()` (lines 37-40) writes the length in one byte, so the forwarded payload must stay at 125 or less
  (126 would mean "16-bit length follows"). `PER_SEC` 40 → 80 (pose and objects can both go every 50 ms).
- Client caps: `SMZ_POSE_MAX` and the `smz_pose_in` length check follow; `SMZ3_WS_MAX` on every host must be ≥ 125
  (seat + 124).
- Kind 2 holds at most 23 entries (kind byte + 4 camera bytes + 23 × 5 = 120 bytes). More than 23 is cut, nearest to
  the partner first.

### 1.2 Room data (poll)

Per player, the room keeps (`newPlayer`, `coop.js:87-90`, and `view`, `:92-98`):

- `tunic`: 0 for the sprite's own colours, else a BGR555 colour (15 bits);
- `label`: whether the player wants their name shown over their head (each viewer can also turn all labels off);
- `sprite`: a hash of the player's Link block (1.5).

New poll field `me: {tunic, label, sprite}`, sent when it changes; `view()` returns them per player.

Room option `share`: `'all'` (default) or `'none'` (race mode: players see each other, nothing is shared). With
`'none'` the server's `take()` refuses `loc`, `flag`, `keys` and rupee events and the client sends none.

### 1.3 Which OAM entries are the partner's objects

The game's ancillae (bombs, arrows, boomerang, hookshot, rod shots, Somaria block, explosions, sparkles, tinks) draw
in many ways: through `Ancilla_AllocateOamFromRegion_A_or_D_or_F` (`$08:FB2B`, every slot below 6, `ancilla.c:671`) and
`_B_or_E` (`$08:F90A`), through `Oam_AllocateFromRegionA-F` directly, through `Ancilla_AllocateOamFromCustomRegion`,
and by setting `oam_cur_ptr` to fixed slots (boomerang `ancilla.c:1394-1397`, carried or upper-floor bomb `:1845-1847`,
morph poof `:4192-4194`, Somaria block `:5021-5023`). Hooking allocators would miss some, so the hook goes around the
one place they all run: the call to `Ancilla_Main` (`$08:8242`) in `Sprite_Main` (`$06:8328`, `sprite.c:1138`).

- Before `Ancilla_Main`, the hook copies the Y byte of each of the 128 OAM entries (`$0801 + 4n`) to `$7F7B00`.
- After it, the hook compares them and sets a bit in `$7F7B80` for every entry whose Y changed. An entry the ancillae
  wrote where the Y did not change (an entry still off screen at `$F0`) is not visible anyway.
- Both steps run only when `$7F7B90` is set (a partner is in the same room or area, set by the host) and either some
  ancilla slot is in use (`$0C4A-$0C53` not all zero) or a weapon tink is showing (`repulsespark_timer`, `$0FAC`, not
  zero: `Ancilla_WeaponTink` draws it without an ancilla slot, `ancilla.c:1202-1232`), so a player alone pays nothing. Cost when it runs: about 128 × 2 short
  loops a frame.
- After the frame the sender reads the marked entries from the OAM buffer (`$0800`, size and X bit 8 from the high
  table at `$0A20`) and sends them as kind 2, with its camera (`$E2`, `$E8`) so the receiver can place them in the
  world.

- The ROM hook goes into `tools/coop/puppet.asm` (generated into `core/z3gen/z3_puppet_data.c`), so it is only in co-op
  ROMs, like the rest.
- Ancillae draw with chars from the sprite VRAM sheets that the area or room loads. A receiver in the same area has the
  same sheets, so the receiver draws them from its own VRAM and CGRAM (2.2). Known exceptions:
  - Arrows: silver arrows use other chars only when the receiver has them. Accepted.
  - The item held up on an item get (ancilla `$22`, `Ancilla_ReceiveItem_Draw`, chars `$24`/`$34`) comes from a buffer
    each game decodes for its own last item (`AncillaAdd_ItemReceipt`, zelda3 `misc.c:713-797`, into `$7E9000+$2D40`),
    so the receiver's VRAM there holds something else. The sender leaves out entries on those chars while an ancilla
    `$22` is active and puts the item id in the message instead; the receiver draws that item's picture (the one the
    co-op notes already show) over the partner's head.
  - Any other ancilla found drawing from that per-player buffer while this is built gets the same treatment.

### 1.4 Sound effects

The game plays a sound by writing `$012E`/`$012F` (and `$012D` for ambient); the NMI sends them to the APU and clears
them (zelda3 `nmi.c:131-134`). The two go to different APU ports (`APUI02`, `APUI03`) with tables of their own, so the
same id is a different sound on each. A co-op ROM hook just before the NMI's write copies each non-zero byte, with its
port, into a small ring at `$7F7AD0`. The sender reads the ring after the frame and sends kind 5 with only the effects in a whitelist made by
the player and their items (sword, spin, bomb set and blast, arrow, boomerang, hookshot, rods, hammer, lifting and
throwing, Somaria, lamp, dash, jump down, item get), so enemies' sounds are not doubled.

The receiver, when the partner is in the same room or area, writes the effect into the same port's byte (`$012E` or
`$012F`) between frames, with the pan bits (bits 6-7, as `Link_CalculateSfxPan` makes them) set from the partner's
screen x. When the local game already has an effect in that byte, the partner's waits one frame and is then dropped;
it never moves to the other port. The host remembers each (port, id) it wrote, and leaves that effect out of its own
next kind 5 when the ring shows it on that port in that frame, so an injected sound is not sent back.

The whitelist comes from the call sites in zelda3's `player.c` and `ancilla.c` and lives in one table in
`core/coop/smz3_coop_sfx.c`.

### 1.5 Sprite bytes

Each player uploads their Link block (the RDC block the run was built with: 0x7000 sheet + 120 palette bytes + 4 glove
bytes = 28,796 bytes, `core/gen/smz3_sprite.c:9-11`) once per room: `PUT /api/coop/sprite {token}` with the raw
bytes, and `GET /api/coop/sprite?room=<code>&seat=<n>` returns them. The server keeps one per seat beside the room in
Redis, with the room's lifetime, refuses any other size, and rate-limits the upload (bucket `c`). Original Link
uploads nothing (`sprite: 0`): the receiver takes it from the unpatched ALttP base ROM it already loads to generate runs
(the running ROM holds the receiver's own sprite, written by `sprite_apply`, `core/ui/smz3_z3.c:48-61, 106`).

The poll's `sprite` hash tells the others when to fetch. A receiver keeps fetched blocks by hash in memory for the
room's life.

## Phase 2. Drawing, shared core

New `core/coop/smz3_coop_draw.{h,c}`, used by every frontend. Each frame, after `smz_coop_frame` and `smz_pose_mine`,
the frontend calls:

```c
int smz_partners_draw(const SmzPartnerDraw *in, SmzPiece *out, int max);
```

`in` holds the poses (`SmzPoses`), the local work RAM, VRAM and CGRAM, each seat's Link block, tunic and label, and
the viewer's options. `out` is a list of pieces, back to front, each an 8×8 or 16×16 tile already decoded to 32-bit
RGBA with its screen position, flips and an OBJ priority (0-3). PC, web and Android blit the pieces; the 3DS draws them
as quads (2.4).

### 2.1 Link

- Which partners: every partner in the same room (indoors) or area and world (outdoors), shown and not stale
  (`SMZ_POSE_STALE_MS`). All of them each frame, no turns, sorted by y like the game's sprites.
- Position: world x/y minus the local camera (`$E2`, `$E8`), with the glide `smz_pose_apply` does today (moved into
  this file). The picture a frame produces is one game frame behind the work RAM: snes9x hands the picture out at the
  start of vblank, and the NMI that uploads that frame's scroll and OAM runs at the start of the next frame
  (`vendor/snes9x_libretro/cpuexec.cpp:341-351, 384-389`; zelda3 `nmi.c:84-87`). So the core keeps the camera of the
  last two finished frames and each host draws with the one its picture shows (2.4).
- Body: frame `j` from the pose. Head tiles from `kLinkDmaSources1[j]`, torso from `kLinkDmaSources2[j]` (`$00:9396`,
  `$00:95F4`), placed by `kLinkSpriteBodys[j]` (`$0D:8000`) with its flip and "not drawn" bits, as the ROM puppet does
  (`puppet.asm:100-112, 176-177`). The tables are read from the local ROM (`SmzCoop.rom`); the tile bytes from the
  partner's Link block (offset = source − `$8000`, +`$200` for the bottom row).
- Palette: the partner's block palette for their mail level (`120` bytes = 4 × 15 colours: green, blue, red, bunny),
  bunny when their `$56` is set, gloves from the last 4 bytes. With a tunic colour set, the mail colours are replaced
  (2.3).
- Sword and shield: their level (from the pose) picks the tiles the game would load (zelda3 `load_gfx.c:485-499`:
  sprite sheets `$5E`/`$5F` decompressed with `smz_z3_decompress`, 3bpp expanded, offset by `kSwordTypeToGfxOffs` and
  `kShieldTypeToGfxOffs`) and the palettes (`kPalette_Sword`, `kPalette_Shield`, read from the ROM; addresses taken
  from zelda3's asset table when built). The pose's gear entries give where each piece goes and whether it is behind
  the body, as today. Decoded once per level and cached.
- Shadow: the pose's shadow entries, from the local VRAM shadow chars (the same in every game).
- Label: the partner's online name (`SmzCoop` players) in the app's small font, centred 4 px above the head, with a
  1 px dark outline, in the seat colour. Viewer option "Partner names: on / off", on by default. When names are off,
  the seat number marker stays, as today.

### 2.2 Objects (ancillae)

Each kind 2 entry, moved from the partner's camera to the local one, is decoded from the local VRAM (4bpp, char and
name-table bits from the attributes) with the local CGRAM palette (attributes bits 1-3, OBJ palettes start at CGRAM
128), with its flips, size and priority. Entries whose world position is outside the local screen are skipped.

VRAM and CGRAM access:
- PC and web: snes9x is linked in; `Memory.VRAM` and `PPU.CGDATA` are read directly (a small `emu_cgram()` next to
  `emu_vram()` in `frontends/pc/pc_emu.c`).
- Android: the core is a separate library (`libsnes9x_libretro_android.so`, built by `build-android.sh` from
  `vendor/snes9x_libretro`). VRAM comes through `retro_get_memory_data(RETRO_MEMORY_VIDEO_RAM)`. CGRAM and the
  priority buffer (2.3) need a new exported function in the core: `smz3_s9x_extra()` returning pointers to
  `PPU.CGDATA`, `GFX.ZBuffer` and `GFX.Screen`'s pitch. It goes in a new `patches/snes9x-libretro-smz3.patch`, applied
  by `build-android.sh` and by the PC build (`build-pc.sh`) so both cores stay the same commit and state format;
  `libretrodroid-readmemory.patch` gets `dlsym` for it.
- 3DS: `Memory.VRAM` and `PPU.CGDATA` are globals of snes9x_3ds.

### 2.3 Priority and colour

- Behind the scenery: snes9x renders the main screen with a depth per pixel (`GFX.ZBuffer`, `vendor/snes9x_libretro/gfx.h:47`).
  A piece's pixel is drawn only where the depth there is not above the depth snes9x gives OBJ pixels of the piece's
  priority, so partners go under bridges, tree tops and the upper floor the way the local Link does. The depth values per
  OBJ priority are read from snes9x's tile renderers when this is built (first step of phase 3) and kept in one table.
- Behind the local Link: when a partner's y is above the local Link's, the partner is drawn first and the local Link's
  pixels win (same OBJ depth, so the test is "not equal to the OBJ depth of priority 2" for those pixels).
- Without the depth buffer (a host that cannot give it) everything is drawn on top: no host should end up there, but
  the code keeps the path.
- Tunic colour: the mail-dependent entries of the Link palette are found by comparing the green, blue and red mail
  palettes in the partner's block (the entries that differ). With a tunic colour set, those entries become the colour
  and a 75 % shade of it, keeping the order of brightness of the originals. Same rule for the local Link (2.5).

### 2.4 Per frontend

- PC and web (`frontends/pc`): `emu_picture()` becomes writable for this. After `emu_run_frame()` and `coop_frame`
  (`pc_main.c` frame loop), the pieces are blitted into `g_pic` (ARGB8888, `pc_emu.c:33-49`) at `x * pw/256` (hi-res
  frames are 512 wide), before the texture upload, so scaling, aspect and the scanline filters apply to partners too.
  With fast-forward only the last frame is shown, so drawing once before upload is enough. `coop_frame` has already
  stored this frame's camera, so the drawing uses the one before it.
- Android: patch `LibretroDroid::handleVideoRefresh` (`libretrodroid.cpp`): when a native video hook is set, copy the
  frame's rows into a 256×224 (or 512×224) RGB565 buffer, call the hook (in `smz3_jni.c`, beside `coop_hook`) which
  blits the pieces, and pass the buffer to `video->onNewFrame`. That runs inside `retro_run`, before this frame's
  frame hook has stored its camera, so the latest stored camera is the one the picture shows. `Smz3CoopOverlay` installs and removes it with the frame hook.
- 3DS: no software frame (`S9xDeinitUpdate` is empty, `3dsimpl.cpp:1400-1403`). After `gpu3dsDrawSnesScreen`
  (`3dsimpl.cpp:997`), the pieces are drawn as textured quads into the `SNES_MAIN` target at SNES coordinates (×2 in x in
  hi-res), with a depth equal to the OBJ depth of their priority, so the GPU's depth test against the PPU layers does
  2.3's job. Their RGBA goes into a 256×256 RGBA4 atlas texture, keyed by (seat, source tile, palette), uploaded when
  it changes. `gpu3dsDrawSnesScreen` draws, at the start of a frame, the picture rendered during the previous one, which
  shows the game frame before that; `smzCoopFrame` stored the latest camera at the end of the previous frame, so the
  drawing uses the one before it, as on PC.

### 2.5 The local player's tunic and the ROM puppet

- Your own tunic colour (1.2) is written into the run's ROM mail palettes when the co-op run starts, the way
  `sm_rom_coop` writes the room's names at every start on 3DS and Android, so you see yourself as the others see you.
  Changing it takes effect at the next start of the run.
- The ROM puppet stops being drawn: the hosts no longer call `smz_pose_apply` (its glide moves to 2.1), so `$7F7700`
  stays 0 and `PuppetFrame`/`PuppetNMI` return at once. The give hook, `LiveOpen` and `MapPartners` in the same patch
  keep working. The puppet code is deleted from `puppet.asm` once every host draws partners.

## Phase 3. Overworld cells and torches

### 3.1 Bushes, rocks, grass, signs, dug ground, graves

These change map16 cells in `$7E2000` (zelda3 `overworld_tileattr`) and are not saved: the game memorizes them
(`Overworld_Memorize_Map16_Change`, `num_memorized_tiles` `$04AC`, list at `$7EF800`) and they come back when the area
is entered again.

- Sender: a new snapshot of the map16 (`$7E2000`) is taken when an area finishes loading (the area or world changes and
  the module is back to `$09` with submodule 0). Each frame outdoors the sender compares the map16 with it, sends new
  differences as kind 3 and folds them into the snapshot. This snapshot is separate from `ow_snap`, which `apply()`
  only takes when a partner's overworld event starts drawing live (`smz3_coop.c`). A cell changed by a live overlay
  (the receiver's own `OW_STEP` drawing) is folded in without being sent.
- Receiver: in the same area and world, put the value into its map16 and queue the cell for the ROM to redraw, through
  the same `$7F7800` list and `OW_STEP` path that draws permanent overworld events today (`smz3_coop.c:395-411`,
  `live_open.asm`), and memorize it with the game's own list so it stays until the area reloads, as an own change does.
  No item drops and no "secret" items: the receiver only sees the tile change.
- A receiver who enters the area later does not get the change (the game would have restored it by then anyway): same
  as ALttPO.

### 3.2 Torches

ALttPO keeps torches in step both ways: the player who lit a torch owns its timer, and the others' games copy it, so it
goes out at the same moment everywhere. Same here.

- Sender: in a dungeon room, the torches are the entries of `dung_object_tilemap_pos` (`$0540`) from
  `dung_index_of_torches_start >> 1` (`$0478`) on; torch t (0-15) is entry `($0478 >> 1) + t`, and its timer is
  `dung_torch_timers` (`$04F0 + t`, zelda3 `misc.c:500`). The sender owns the torches it lit itself (bit 15 set while
  no partner's message for this room had it lit) and sends kind 4 with their mask and timers.
- Receiver, in the same room:
  - a partner's torch that is not lit here: the co-op ROM lights it with the game's own routine. A new command at
    `$7F7AF0`, read by `live_open.asm`, sets `$0333 = $C0 | t` and calls `Dungeon_LightTorch` (`$01:F3EC`), which adds
    its own `$0478 >> 1` (zelda3 `misc.c:470-500`), so the tile, the lights-out brightness and the room's torch counter
    change the way they do when the receiver lights it;
  - a partner's torch that is lit here: its timer at `$04F0 + t` is set to the owner's;
  - a torch the owner no longer lists (it went out there): its timer is set to 1, so the game puts it out on the next
    tick through its own `Dungeon_ExtinguishTorch` path (`dungeon.c:5040`).

## Phase 4. Options and screens

- Co-op room screen (create): "Share progress: On / Off (race mode)".
- Co-op options (Options menu, co-op section), on every frontend:
  - "Tunic colour": Sprite's own, or a colour (the four seat colours plus a picker of 15-bit RGB in steps of 8 on PC,
    web and Android; a 16-colour palette on the 3DS).
  - "Show my name to partners": on by default.
  - "Partner names": on by default.
  - "Partner sounds": on by default.
- The RUN tab's co-op player list shows each tunic colour next to the name.
- Help text and `docs/PLAN_COOP.md` "Decisions" updated.

## Phase 5. Discord activity (PC only)

ALttPO shows an activity on Discord. On PC (not web), when Discord is running, the app sets "Playing SMZ3 Universe:
ALttP co-op, N players" through Discord's local IPC (`discord-ipc-0` socket on Linux and macOS, named pipe on Windows),
with an option to hide the room code. No SDK: the IPC is a handshake plus JSON frames. Off by default.

## What was built differently

- The pose message carries Link's whole OAM run (12 entries) and the 16 tile sources of the frame, not a pose number.
- The Link block goes to the server as base64 (POST and GET `/api/coop/sprite`).
- Names are drawn by the shared core with its own font, on every frontend.
- The tunic is one of 16 colours (the sprite's own first), the same list on every frontend, not a free colour.
- The item held up on an item get is not sent (its tiles are each game's own).
- The sound whitelist lives in `smz3_coop_pose.c`.
- The relay allows 120 messages a second per player.
- Race mode is chosen when the room is made (Share progress Off), not changed later.
- Discord needs the application's id built in (`SMZ3_DISCORD_APP` in `frontends/pc/pc_discord.c`); without it the
  option is hidden.

## Order, size and checks

| Step | Work | Size |
|------|------|------|
| 0 | 3DS fast channel fix | small |
| 1 | protocol, relay caps, room fields, sprite upload, race mode | 1-2 days |
| 2 | shared drawing core + PC/web | 3-4 days |
| 2 | Android video hook and core patch | 2 days |
| 2 | 3DS quads, atlas, depth | 3-4 days |
| 3 | cells and torches (ROM hooks + host) | 2-3 days |
| 1.3, 1.4 | object and sound hooks | 2 days |
| 4 | options and screens on four frontends | 2 days |
| 5 | Discord | 1 day |

Each step lands on main on its own, behind what already works: until a host draws partners it keeps the ROM puppet.
Release notes go into `docs/release-notes/unreleased.md` as each step lands.

Checks each step needs before release (run only with the owner's yes): two PC clients on staging (PC with web for the
browser path), then Android and 3DS on devices, in Link's house, the castle (bridges, upper floors), Kakariko
(bushes, graves), a dark dungeon (torches), and with four players in one room.

## Open points to settle while building

- snes9x's depth values per OBJ priority, and whether `GFX.ZBuffer` is still valid after `S9xDeinitUpdate` on the
  libretro build (it should be: it is only cleared at the start of the next frame).
- The SNES addresses for the NMI sound hook (1.4) and the `kPalette_Sword`/`kPalette_Shield` ROM offsets.
- The 3DS OBJ depth per priority, from `S9xDrawOBJSHardware` (`gfxhw.cpp`, `priorityOffset` = (Priority + 1) × 3 ×
  256 + depth), so the partner quads use the same values. (`Depths` in `gfxhw.cpp:22` is the BG tile bit-depth
  table, not this.)
