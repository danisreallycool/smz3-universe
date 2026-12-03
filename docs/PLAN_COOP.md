# Plan: online co-op (shared seed, shared progress, partner puppet)

Status: plan, nothing built. Listed as an idea in `docs/FUTURE_IDEAS.md`.

## What it is

Two players (later up to four) play the same seed at the same time, each in their own emulator. Everything that counts
as progress is shared: items, upgrades, keys, opened chests, bosses, pendants and crystals, overworld events. When one
player opens a chest, the other gets the item and the chest is open in their world too. Each player keeps their own
body: position, health, magic and the room they are in.

Each player also sees a puppet of the partner: the partner's Link drawn in the game when both are in the same room
or overworld area, at the partner's position, facing their way, walking and swinging the sword. Elsewhere, the partner
is a marker on the tracker map and an arrow at the edge of the screen.

Order: A Link to the Past seeds first, then Super Metroid, then SMZ3. Every platform: PC, web, Android and 3DS.

## What already exists (and what does not)

| Need | State today |
|------|-------------|
| Read RAM every frame | Yes on all platforms: PC/web `emu_wram()` / `emu_sram()` (`frontends/pc/pc_emu.c`), Android `GLRetroView.readMemory` (`patches/libretrodroid-readmemory.patch`), 3DS `Memory.RAM` / `Memory.SRAM` |
| Write RAM | Yes on all platforms (shortcuts, `smz_prepared_apply` writes boss flags; Android through `writeMemory`) |
| Which game is running (SMZ3) | `smz3_current_game` (`core/smz3_state.c`): SRAM `0x33FE` |
| Where SMZ3 parks the game not running | ALttP save block live at WRAM `0xF000` ($7EF000), parked at SRAM `0x0000` while SM runs; SM items live at WRAM `0xD870`, parked at SRAM `0x20C0` (`core/smz3_state.c`) |
| Location flags | `smz3_location_cleared` (`core/smz3_state.c`): chests at $7EF000 + room*2, misc checks at $7EF280 + offset |
| Which item is where | `smz_logic_item_at` (SMZ3), `smz_z3_rebuild` → `item_at` (ALttP alone), `seed.item_at` (SM alone) |
| Check detection | `smz_tracker_tick` → `recent_checks` (`core/ui/smz3_tracker.c`) |
| Link position, room, area | Used by the tracker: $22/$20, $A0, $8A, $1B, $040C, dark world bit (`core/ui/smz3_discovery.c`) |
| Link facing and pose | Not used anywhere yet |
| Drawing at game-pixel positions | Not on any platform. Overlays are window-space (PC), Android Views (Android), and a 400x240 canvas re-uploaded only when it changes (3DS) |
| Link / Samus graphics | `.rdc` sprite packs in `assets/sprites` and `vendor/SMZ3CasSprites`; only patched into the ROM, never decoded to pixels (their pictures are pre-made `.pv` files). 4bpp tile decoders exist in `core/ui/smz3_smmap.c`, `core/gen/smz3_romderived.c` and `core/gen/smz3_goalicons.c`; `smz_original_previews` already draws the base ROMs' standing Link and Samus to RGBA |
| Network | HTTP request/response only: PC runs the `curl` binary per request, web uses XHR, Android `HttpURLConnection`, 3DS `httpc` over plain HTTP (the 3DS build also links curl with mbedTLS, used for the HTTPS self-update from GitHub). Races poll every second in the ready room and every 2 seconds during play. No WebSocket or UDP anywhere |
| Server | Node `http` with no packages, Redis through its own client, race rooms in `server/ladder/race.js` |

So progress sharing can be built on what is there; the puppet needs two new things: a faster channel and a way to draw
the partner.

## Design

### 1. Rooms

A co-op room works like a race room (`server/ladder/race.js`, `docs/RACES.md`): create, share a code, join, everyone on
the same app version, the host picks the seed settings, a shared start. New room kind `coop`, 2 players at first. The
room also holds the merged progress (below), so a player who reconnects or restarts gets everything back.

### 2. Progress sharing (ALttP)

The shared part is the ALttP save block ($7EF000-$7EF4FF in WRAM while ALttP runs). Each byte range gets a merge rule:

| Range | What | Rule |
|-------|------|------|
| $7EF000-$7EF27F | Per-room words: chests, doors opened, keys and heart pieces taken, boss beaten | OR |
| $7EF280-$7EF2FF | Overworld event flags (items taken on the overworld, opened entrances, etc.) | OR |
| $7EF340-$7EF37B, item and upgrade bytes only | Sword, shield, mail, gloves, Y items, heart containers, half magic. The range also holds rupees, health, magic, bombs, arrows, bottles, dungeon item bits, pendants and crystals: those follow their own rows | max, per byte |
| $7EF35C-$7EF35F, $7EF34F | Bottles: a bottle is owned when its slot is non-zero. $7EF34F is the bottle selected in the menu (1-4, 0 for none); it is not a count | owning is shared: when the partner gains a bottle, an empty one goes into the first zero slot, and $7EF34F is set only if it is 0; what each bottle holds stays per player |
| $7EF38C, $7EF38E | Swap item bits (shovel/flute, mushroom/powder, bow kinds) | OR |
| $7EF374, $7EF37A | Pendants, crystals | OR |
| Small key counts | Current-dungeon count and the per-dungeon counts | events: +1 when a key is picked up, −1 when one opens a door; the door's own flag travels with OR |
| Big keys, maps, compasses ($7EF364-$7EF369) | bit sets | OR |
| Rupees ($7EF360-$7EF361, one 16-bit word) | | deltas on the whole word (each player's gains and spends are applied to both) |
| Health, magic, bombs, arrows, bottle contents | | per player, not shared |
| Progress bytes ($7EF3C5 game state, $7EF3C6 flags, $7EF3C7 map marker) | | max / OR |

The exact addresses of the key counters and of the progress bytes, and which bytes in $7EF340-$7EF37B can go down in
normal play (a bottle emptied, the sword handed to the smiths), are checked against the ALttP disassembly in spike S2
before any code uses them. A byte that can go down legitimately is not merged with max.

How it runs:

- Each client keeps the last state it agreed with the server (`base`). Every tracker tick it compares its live block
  with `base`; a difference is a local change and is sent as `{offset, value or delta}`. This is what keeps changes
  from echoing back and forth.
- The server merges every change into the room's state with the rules above and sends the merged result (or the
  changes since a sequence number) to the others.
- A client writes remote changes into RAM only at safe moments: the game's module byte ($10) is normal play in a
  dungeon (07) or on the overworld (09), with its submodule ($11) at 0: no text box, no menu, no transition (S2
  confirms the submodule test). Otherwise it waits.
- Remote items appear without the game's "item get" animation, so the client shows a notice ("Partner found the
  Hookshot"), the same style as race news. Which item came from which location comes from the seed (`item_at`) and the
  partner's `recent_checks`.
- Known side effects to check in S2: a new sword, shield or mail changes Link's graphics and palette, which the game only
  reloads on its own item get; a chest opened by the partner in the room you are standing in stays drawn closed until you
  leave (the live room state is $0402/$0403). Each one gets either a fix (write the live copy too, trigger the reload) or
  an accepted, documented quirk.

This part needs few messages (a few per minute), so it can run over the existing HTTP polling. It does not wait for the
fast channel.

### 3. Fast channel (for the puppet)

The puppet needs the partner's position 10-15 times a second; one HTTP request every 1-2 seconds is far too slow, and on PC
each request starts a `curl` process.

- Server: a WebSocket endpoint in `server.js`, written by hand like the rest (no packages): the upgrade handshake,
  text or binary frames, ping/pong. It relays each player's small puppet message to the others in the room; it does not
  store it.
- Clients: one small shared C WebSocket client in `core/` over plain sockets: BSD sockets on PC, Linux and Android
  (through JNI), Winsock on Windows, `soc:u` sockets on the 3DS. The browser uses its own `WebSocket`.
- Encryption: the browser must use `wss://` from an https page. On the 3DS the console's own HTTPS (`httpc` over the
  system SSL service) never reached our server, which is why its API calls use plain `http://api.smz3.com`; but the 3DS build already links
  curl with mbedTLS and makes HTTPS connections with it, so `wss://` over a `soc:u` socket wrapped in mbedTLS is possible.
  S1 measures its CPU cost on an Old 3DS. Decision for the owner: `ws://` everywhere outside the browser (simplest,
  cheapest on the 3DS) or `wss://` everywhere (mbedTLS on the 3DS; PC needs a TLS library linked, it has none today).
- Through Cloudflare: Cloudflare passes WebSockets on proxied hosts; spike S1 confirms it for both `ws://` (port 80)
  and `wss://`, and that idle connections survive (ping every 20-30 s).
- Message: about 16 bytes, binary: game, world (light/dark), indoors, room or area id, x, y, facing, pose id,
  animation frame, sword state, sprite pack id. Sent at 12 Hz while moving, 2 Hz when still.
- If the channel drops: progress keeps flowing over HTTP; only the puppet stops (shown as "partner: no signal").

### 4. The puppet (level b)

Shown when both players are in the same overworld area (same world) or the same dungeon room; position on screen =
partner position − own camera scroll. The partner moves smoothly between messages (interpolation, about 100 ms behind).

Two ways to draw it, decided in spike S3:

- A. Frontend overlay. Build a frame atlas of Link from the partner's sprite pack (`.rdc` graphics + palette) and
  draw the right frame at the right game pixel on each platform:
  - PC/web: a texture drawn over the game texture, mapping game pixels to the game rectangle.
  - Android: drawn in the GL view's coordinates (the game's viewport inside the view), or in C before the frame is shown.
  - 3DS: the existing card canvas is re-uploaded only on change, too slow for something that moves every frame; the
    puppet gets its own small texture (the atlas, uploaded once) and one textured quad per frame through the same
    `gpu3dsAddSimpleQuadVertexes` path, with the UVs of the current frame.
  - Limits: the puppet is always drawn above the game (it does not go behind trees, roofs or the HUD), and only the poses
    in the atlas exist.
- B. Inside the game (ROM patch). A small 65816 hook in the ROM reads a partner block the client writes into free
  WRAM and draws a second Link with the game's own Link drawing data, through the game's own sprites (OAM) and a free
  VRAM area for the partner's tiles. Layering and every pose come out right, identically on every platform, with no
  drawing code in any frontend. But each player's skin is written into their own ROM, so the hook draws the partner
  with the local player's skin and palette; showing the partner's own skin means loading their graphics and palette
  into free VRAM and CGRAM as well. Costs: 65816 work, finding free VRAM and OAM slots, the 128-sprite limit and
  sprite flicker in busy rooms.

Pose: Link's facing and action state are read from RAM ($2F facing, plus the action and animation bytes; the exact
bytes are found in S3, none are used in the code yet). For A, a table maps those states to atlas frames: standing,
walking (4 directions), sword swing and spin, item use, swimming and falling get their own frames; any other state shows
standing in its direction.

Recommendation: run S3 on B first (one or two days); if B is not workable, A.

### 5. Super Metroid and SMZ3

- SM progress: item bits (live at WRAM $D870, parked at SRAM $20C0 in SMZ3), bosses ($D828), doors and keycards,
  map stations: OR; energy and reserve tanks, missiles/supers/power bombs maximums: max; current ammo and energy: per
  player. Same `base`/merge flow.
- SM puppet: Samus's position and pose ($0AF6/$0AFA, room $079B; pose bytes found in a spike); same A/B choice.
- SMZ3 (built, [coop/S4_SM_SHARING.md](coop/S4_SM_SHARING.md) §8): partner items of both games go through the combo
  ROM's receive queue, which each game reads on its own terms, so an item is given whichever game the player is in.
  Flags are written only while their game runs (the parked blocks sit behind checksums and buffers); small keys travel
  as counts and rupees as deltas, as in ALttP alone. One player can be in Hyrule while the other is in Zebes. No puppet in
  SMZ3 yet: the ALttP puppet's ROM code fits only the ALttP-alone layout.

### 6. Platforms and performance

- The merge, protocol and puppet state code is one shared C module (`core/coop/`), used by PC, web and 3DS directly and
  by Android through JNI, like `smz3_wgnotice.c`.
- 3DS: the tracker reads once a second today. Progress sharing can stay at that rate. The puppet needs the partner's
  message read and its frame drawn every frame: one quad, no canvas upload. On an Old 3DS the puppet updates at a lower
  rate when the frame is tight (`gTight`) and stays visible.
- Rate limits: the WebSocket is one connection per player; the HTTP progress messages fit inside the race buckets.
- Before the fast channel exists, each progress message also carries the player's game, world and area or room, so the
  tracker map can show a coarse partner marker (updated about once a second).

## Phases

| Phase | What | Platforms | Done when |
|-------|------|-----------|-----------|
| S1 | Spike: hand-written WebSocket on `server.js`, C client, through Cloudflare (ws and wss), from a 3DS | server, PC, 3DS | a 3DS and a PC exchange 12 messages/s for 10 minutes through api.smz3.com |
| S2 | Spike: ALttP merge rules and safe writes, against the disassembly | PC | a table of every shared byte with its rule and its side effects |
| S3 | Spike: puppet B (ROM hook), fallback A | PC | a second Link walking and swinging in the same room, from recorded positions |
| 1 | Co-op rooms + ALttP progress sharing over HTTP, notices, coarse partner marker on the tracker map | server, PC, web | two PCs finish an ALttP seed together |
| 2 | ALttP progress sharing on Android and 3DS | Android, 3DS | the same on a phone and a 3DS |
| 3 | Fast channel + ALttP puppet + live map marker and edge arrow | all | each player sees the other walk and fight in the same room |
| 4 | Super Metroid sharing and Samus puppet | all | two players finish an SM seed together |
| 5 | SMZ3 | all | a seed finished with one player in each game part of the time |

Phases 1 and 2 are playable on their own: shared progress, and the partner as a coarse marker on the tracker map.

## Risks

- Merge edge cases (keys spent on different doors, items that can be lost, a player who reloads an old save state):
  S2 lists them; save states and rewind are off in co-op rooms, as in races.
- Desync after a crash: the room keeps the merged state; a client that comes back writes it all at its first safe
  moment.
- Puppet on 3DS: depends on S1 (latency) and on the per-frame quad cost; the fallback is the map marker only.
- ROM hook (B): free VRAM/OAM may not exist in every room; if so, A.
- Cloudflare and WebSockets on plain HTTP: if `ws://` does not pass, the 3DS connects to the VM's direct host.
- Seed rules: co-op rooms disable things that cannot be shared consistently (save states, rewind, plando).

## Spike results (2026-11-30)

**S1, fast channel.** The relay (`server/ladder/coopws.js`) is live at `/api/coop/ws`; `core/net/smz3_ws.c` is the
client (POSIX, Winsock, 3DS `soc:u`, and the browser's WebSocket). `smz3 coop-ping` from a Linux PC through
`ws://api.smz3.com` (Cloudflare, Caddy): about 16 ms round trip, no message lost. `https://` reaches the relay too, so
`wss://` works from the browser. Still open: the 3DS side (`SMZ3/coop-ping.txt`, results in `SMZ3/coop-ping.log`).

**S2, ALttP sharing** ([coop/S2_ALTTP_SHARING.md](coop/S2_ALTTP_SHARING.md), every byte with its source). What changes
in the design above:
- `max` is wrong for progressive and counted items (sword, shield, mail, gloves, magic, heart containers and pieces,
  bomb and arrow capacity, triforce pieces): the ROM computes the next level from the current one, so two pickups close
  together would become one. These travel as item events, one per location, deduplicated by the server, and each client
  gives them through the ROM's own `Link_ReceiveItem` path from a gated hook (progressive levels, keys and Link's
  graphics come out right; the item animation can be skipped).
- Room flags for the room the player stands in wait until they leave it: the game writes its live copy over the save
  word on exit, and a chest the partner opened still gives its item if it is drawn closed. In ALttP alone the ROM opens
  that room's chests, doors, curtains and blast walls in front of the player instead, takes away an item lying there,
  draws an area's event overlay at once, and a notice covers what it cannot draw (S2 §6).
- Small keys: the per-dungeon counters `$7EF37C`+i are shared from a server count built from key sources and opened doors;
  `$7EF36F` is only the live copy of the current dungeon.
- More bytes to share: `$7EF379` (boots dash, flippers), `$7EF410`-`$7EF411` (NPC items), the overworld range up to
  `$7EF33F`, and the others listed in the document. Per player: bow, boomerang, mushroom/powder and shovel/flute
  selections (ownership travels in `$7EF38C`/`$7EF38E`), and the floodgate and swamp water bits.
- Safe moment: the combo ROM's own multiworld test (`$10` 07/09, `$11` 0, `$02E4` 0, `$03EF` 0, `$5D` in 00/04/11/17,
  ten normal frames in a row).

**S3, puppet B** ([coop/S3_PUPPET_B.md](coop/S3_PUPPET_B.md)). Workable for one partner: the message carries Link's
body frame (`$0100`) and pose index, and the hook draws them with the game's own tables, so every body pose comes out;
same hook points in both bases, data in `$7F7700` (written only while ALttP runs in SMZ3). Limits: one free tile area
(the follower's), so one puppet, hidden while a follower walks with you; no free sprite palette, so the puppet has the
local player's colours (a per-partner colour only in rooms where an enemy palette is unused, or a small marker).
Decision: puppet B for the nearest partner, overlay A for the others.

Prototype (`tools/coop/puppet_proto.asm`, asar onto a generated ALttP seed, run headless with `smz3 selftest`): a frame
hook at `$00:8056` draws the puppet's body from the game's own tables through the game's OAM allocator, and an NMI hook
at `$00:8B62` uploads the partner's body frame into the follower cells. Seen working in Link's house and on the
overworld: the puppet stays at its world position while the camera moves, goes behind Link when Link is below it and in
front when above, and shows a body frame of its own (facing up, walking down, walking sideways, jumping) while Link
stands still, with the partner's number (1-4, white on a dark outline from Link's own palette) over its head so it is never taken for your own Link ([screenshots](coop/s3_puppet_proto.png)). Not done yet: shadow, sword, the SMZ3 build, recorded movement.

## Phase 1 design (after the spikes)

Items travel as **location checks**, the way multiworld does it, not as copied inventory bytes:

- A client sends `{loc}` when the tracker sees one of its locations become cleared (`SmzTracker.cleared`). The server
  keeps the room's set of checked locations; a location already in the set is a duplicate and goes no further.
- A client that receives `{loc}` for a location it has not cleared itself:
  1. gives the item placed there (`smz_logic_item_at`) through the ROM's own receive path, so progressive levels,
     keys, graphics and the HUD come out as on an own pickup;
  2. sets the location's flag (the room or overworld bit, as the tracker reads it), so the chest is open and the item
     can't be taken again. The flag of the room the player stands in waits until they leave it (S2 §1); in ALttP
     alone its chests and doors open live, and the item of a location there is given at once, its sprite taken away
     (S2 §6).
- The ROM's receive path:
  - ALttP alone: not the base patch's service mailbox (`$7F5300`, `SCM_GIVE`): giving through it ends in the
    randomizer's fatal error screen, even in Link's house. Co-op runs get their own frame hook instead
    (`z3_rom_coop_hooks`, bank `$B8`): with `$7F7741` set it calls `Link_ReceiveItem` for the item in `$7F7740` once the
    module is 07 or 09, its submodule 0, Link on foot and not knocked back, held or paused, the way the NPCs give theirs
    (`$02E9` = 0, held up). The client sets it only after ten frames in a row at the safe moment (S2 §3), one item at a
    time. With shared rupees a partner's rupee item is not given: the finder's counter already sends it as a delta.
  - SMZ3: the combo ROM's own multiworld queue (`$A26000`, read and write pointers at `$A26600`/`$A26602`), gated in the
    ROM and with its "received from another player" message, switched on by `config_multiworld` (`$F47000`) in co-op
    seeds only. The Super Metroid side has the same queue.
- Besides items, a few bit sets still travel as `{flag, offset, mask}` with OR (doors opened, overworld events and
  entrances, NPC flags, dungeons completed, progress flags; masks from S2 §1, water bits excluded), small keys follow
  S2 §2, and rupees travel as deltas when the room shares them.
- Over HTTP like the race poll (one request a second): `POST /api/coop/poll {token, since, esince, events, where}`
  returns the room's system lines after `since` in `log` (shaped like a race's, so the race screens read the room) and
  the others' events after `esince` in `events`. Rooms (`server/ladder/coop.js`): create, join by code, up to 4 seats, the host's seed
  settings, everyone on the same app version; the room keeps the merged state so a player who comes back gets it all.
- The client side is one shared C module (`core/coop/`), used by PC, web and 3DS directly and by Android through JNI.
- PC and web (first host): the start menu shows a Co-op row in A Link to the Past (`race.coop_ok`, set by the host), with
  Create a room (private, or public and listed), Join with a code and Find a room (`GET /api/coop/open`: public rooms
  with a free seat and someone in them lately, running ones too). The room screen is the race's, with Start co-op for the creator (one player is
  enough; others can join a running room and get its state). The race thread (`pc_race.c`) talks to `/api/coop/` and
  its poll carries `coop_poll_fields`; the run is built in `COOP_SLOT` from the room's settings, and `pc_coop.c` runs
  `smz_coop_frame` after every emulated frame and shows the partners' finds as notes. Leaving the run keeps the room:
  its code takes the same device back in, with the run and its save as they were (`runs/slot<COOP_SLOT>.coop`).
- The partner's puppet (PC and web): co-op ROMs get tools/coop/puppet.asm (generated into `core/z3gen/z3_puppet_data.c`
  by tools/coop/gen_puppet_c.py; `$B8:8100`, chained after the give hook, and the NMI hook at `$00:8B62`). `pc_coop.c`
  keeps the fast channel open (`/api/coop/ws`, room = the code, seat = the player's) and sends 12 bytes every 50 ms:
  x, y, layer, body frame (`$0100`/2), indoors, room or area, dark world, shown, then the sword's and shield's tile
  sources and the sword, shield and shadow entries Link drew (docs/coop/S3_PUPPET_B.md). The host side is
  `core/coop/smz3_coop_pose.c`, shared by every frontend. The ROM draws one puppet a frame: with several partners in
  the same room (or the same area and world outdoors), heard from in the last second, they take turns frame by frame,
  each with their seat as the marker.
- 3DS: the same rooms and screens (`patches/snes9x_3ds-smz3.patch`, `source/smz3coop.cpp`). The race thread talks to
  `/api/coop/` (`smzRaceSetApi`) and its poll carries the co-op fields; the run is built in slot 35 with
  `z3_rom_coop_hooks` written into its ROM file (Super Metroid: `sm_rom_coop` with the room's names, written again at
  every start), and the room code in `slot35.coop` beside the run keeps the run and save for that room. After every
  emulated frame `smz_coop_frame` runs on the work RAM (Super Metroid's queue in the emulator's own save RAM, through
  `smz_coop_set_sram`), and in ALttP `smz_pose_mine` and `smz_pose_apply` too. A
  partner's item is read from the ROM the emulator has loaded, so the host keeps no copy of it. The partners' finds show
  as the game's top right notes. The fast channel runs in its own thread below the game's priority, and soc:u is up
  only while a co-op run plays.
- Android: the same Co-op row and room screens (`uiCoopEnable`, `uiRaceCoop` in `frontends/android/jni/smz3_jni.c`);
  `RaceClient.coop` sends the room's requests to `/api/coop/`. On Start co-op the menu builds the run in
  `RaceClient.COOP_SLOT` with `z3_rom_coop_hooks` (Super Metroid: `sm_rom_coop` with the room's names) already in the ROM
  file, and keeps it while `runs/slot<COOP_SLOT>.coop` holds the same room code. The game runs in its own process: `Smz3CoopOverlay` takes the room's token over, calls
  `coopBegin`, and hands `coopHook` to LibretroDroid's frame hook (`patches/libretrodroid-readmemory.patch`), so
  `smz_coop_frame` and the puppet's `smz_pose_mine`/`smz_pose_apply` (ALttP only) run on the emulator's own work RAM after
  every frame, on the emulation thread, with the live save RAM handed to `smz_coop_set_sram`. The poll carries `coopPollFields` and its answer goes to `coopPollDone`; a native thread keeps
  the fast channel; the partners' finds show top left for four seconds.

## Decisions (owner, 2026-11-30)

0. Co-op is offered in A Link to the Past Randomizer only, for now. The Super Metroid and SMZ3 code (phases 4-5,
   docs/coop/S4_SM_SHARING.md) stays in the tree, unused: the menu shows no Co-op row there and the server takes z3 rooms
   only.

1. Fast channel: plain `ws://` on PC, Android and 3DS (one code path, cheap on the 3DS; the puppet messages carry no
   secrets), `wss://` in the browser, which requires it. `wss://` on the 3DS stays possible through mbedTLS if wanted later.
2. Rupees and consumables are room options, chosen by the host: rupees shared or per player (default shared), bombs and
   arrows shared or per player (default per player).
3. Puppet: B, if S3 shows it can be done, with each partner in a palette of their own when free sprite palettes allow it
   (S3 answers how many there are). A is the fallback.
4. Rooms of up to 4 players (3 puppets each). The protocol and the relay take 4 from S1 on.

Later (2026-12-03, docs/PLAN_COOP_OVERLAY.md), replacing 3:

5. Partners are drawn by each app over the game's picture, all of them at once, each in their own sprite and tunic, with
   their names, shots, sounds, overworld cells and torches. The ROM puppet is gone from the ROM.
6. Each player picks a tunic colour from a list of 16 (the sprite's own first), the same on every platform, and sees
   their own Link in it too.
7. A room can be made with Share progress Off (race mode): nothing is shared, players only see each other.
8. PC shows the co-op run as a Discord activity, off by default, with the room code hidden unless chosen.

## Tested on staging (PC, 2026-11-30)

Two PC clients and a scripted partner on the staging server:

- ALttP: rooms, a chest opened by one player gives its item to the other with the finder's name; rejoin keeps run and
  save; shared rupees not doubled; a partner's small key reaches the dungeon's counter (a repeated key with the same cause
  is counted once); puppets with sword, shield and shadow, in front of or behind the body as the partner's game drew them,
  several partners taking turns.
- Super Metroid: a partner's item comes through the receive queue ("YOU RECEIVED ... FROM name"), the queue's read
  pointer moves and the location is recorded in the shadow.
- SMZ3: both clients receive a partner's item, from either game, while in Super Metroid; a run left unsaved and started
  again gets the partner's item once more, once.

Not run: 3DS and Android (they build), two real players picking up SMZ3 items or sharing bosses and doors.
