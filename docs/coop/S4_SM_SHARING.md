# S4: Super Metroid sharing for co-op (SM alone and SMZ3)

Read-only design, the Super Metroid counterpart of [S2_ALTTP_SHARING.md](S2_ALTTP_SHARING.md). It follows the
Phase 1 design of [PLAN_COOP.md](../PLAN_COOP.md): items travel as **location checks**, each receiver gives the item
through the ROM's own receive path, then sets the location's flag. Nothing here was run in a game: every claim comes from
the sources below, and the ones that rest on vanilla RAM knowledge alone are marked **(confirm)**.

Sources and the prefixes used in citations:

- **B** = tewtal/sm_randomizer_rom at `c8af9fe` (v11.0), the source of our base patch `patches/sm_randomizer.ips`
  (docs/SM.md "Pinned upstream"; `tools/build_sm_ips.sh`). It lives in the main checkout at
  `vendor/tewtal-SMZ3Randomizer/sm_randomizer_rom/src` (vendor/ is gitignored). LoROM, SRAM at `$70:0000`.
- **C** = `vendor/SMZ3Randomizer/alttp_sm_combo_randomizer_rom/src`, the combo ROM (SNES addresses `$A0:6000` and up
  are cart SRAM offset `0x0000` and up, 8 KB per bank: `$A26000` = SRAM `0x4000`).
- **R** = this repository.
- **V** = vanilla Super Metroid RAM and routines as documented by the community disassembly (P.JBoy's bank logs and RAM
  map). Not vendored, so V-only claims carry **(confirm)** unless the repo or B/C already use the same address.

## 0. Findings that change the plan

1. **SM alone needs no new ROM code.** Our base patch already contains a gated receive queue, the same design as the
   combo's: entries in SRAM `$70:2000` (4 bytes each: player word, item word), read pointer `$70:2600`, write pointer
   `$70:2602` (B multiworld.asm:5-14). The handler runs at the end of the main gameplay routine (hook at `$82:8BB3`,
   B multiworld.asm:136-148), only in game state `$0998 = 8`, and gives each item through the vanilla pickup routine
   with a "YOU RECEIVED *item* FROM *player*" message box (B multiworld.asm:97-110, 165-169). It is off because
   `config_multiworld` (`$CE:FF00`, PC `0x277F00`, B config.asm:1-5) is 0; R core/smgen/sm_patch.c:130 and docs/SM.md
   note that our patcher never writes it. A co-op SM ROM sets that word to 1 and writes the partners' names into the
   player table at PC `0x1C5000` (`$B8:D000`, B main.asm:65-66; R core/smgen/sm_patch.c:69-79, 133).
2. **SMZ3 has the queue switched on already, in every seed.** R core/gen/smz3_patch.c:104 writes `config_multiworld`
   (`$F47000`) = 1, and the locations patch fills the item table at `0x386000` for every location
   (R core/gen/smz3_patch.c:506-524), as TrackerCouncil's generator does (its `EnableMultiworld` path). PLAN_COOP's
   "switched on in co-op seeds only" is out of date; co-op ROMs only need the partners' names written.
3. **`max` is wrong for tanks and ammo, as it was for ALttP's progressive items.** Each energy tank adds 100 to
   `$09C4`, each missile pack 5 to `$09C8` (the vanilla routines the item table points at, B items.asm:70-93). Two
   partners picking up two tanks at once would read as one under `max`. Tanks and ammo travel as location checks, given
   by the ROM, never as merged bytes.
4. **SM loses progress on death, ALttP does not.** Loading a save restores `$7ED870` and the inventory from SRAM, and the
   queue's read pointer goes back to the value saved with it (`SPTR $70:2604`; save B credits.asm:173-176, load
   :200-203; combo C multiworld/multiworld.asm:64-78, C sm/transition.asm:201-228). So the ROM gives again every
   partner item received after the last save, by itself. The client must not enqueue those again (§1.4), and must put
   back the location flags they carry (§2).
5. **A partner's item in the room you are in can be taken twice.** Item PLMs test the location bit only when they spawn
   (`IBranchItem` at the start of every item PLM, B items.asm:138-153); a live PLM still gives its item when touched.
   The fix is to hold both the give and the flag while the item's PLM is alive in the current room (§1.3, §2), which
   needs no room table: the PLM list in WRAM says it.
6. **SM location id = item bit index = PLM room argument.** Location `id` in our SM world (R core/smgen/sm_world_gen.c:293
   on) is the bit number in `$7ED870`: id 0 is byte 0 mask `0x01`, id 12 is byte 1 mask `0x10`, id 7 (Bombs) byte 0
   mask `0x80`, which is exactly what the tracker table holds (R core/smz3_locations.c:36-40). The vanilla item PLMs
   carry the same number as their room argument (`$1DC7,x`, read at B items.asm:201, 271). One number joins the tracker,
   the generator, the SMZ3 item table (`0x386000 + id*8`, R core/gen/smz3_patch.c:522) and the PLM list.

## 1. Giving a partner's item

### 1.1 SM alone: the base patch's queue

| What | Where | Source |
|---|---|---|
| Switch | `config_multiworld` word at `$CE:FF00` (PC `0x277F00`), 0 off, 1 on | B config.asm:1-5 |
| Queue entries | SRAM `0x2000 + 4*k`: word player id, word item id (0-20) | B multiworld.asm:5, 112-134 |
| Read / write / saved pointer | SRAM `0x2600` / `0x2602` / `0x2604` (words) | B multiworld.asm:6-8 |
| Init | at every reset `init_memory` → `mw_init`, which clears `0x2000-0x2FFF` once and marks `0x26FE = $CAFE` | B common.asm:1-8, credits.asm:127, multiworld.asm:24-50 |
| Gate | main gameplay routine, `$0998 == 8` only; all pending entries in one frame | B multiworld.asm:136-145 |
| Give | `mw_receive_item`: puts the item's quantity in `$CC`, message `$1E` in `$CE`, then calls the vanilla pickup routine from the item table through `mw_call_receive` (click sound `$37`) | B multiworld.asm:97-110, items.asm:379-386 |
| Message | box `$1E` "YOU RECEIVED / *item* / FROM / *player*"; `$CE` overrides the box id (`fix_1c1f`); item name from `item_names`, player name from `rando_player_table + id*16` | B multiworld.asm:165-169, 185-206, 210-251, 264-276 |
| SRAM size | header SRAM byte `$04` (16 KB), so `$70:2000-$3FFF` exists | B main.asm:27-30 |

Item ids are the index into `sm_item_table` (B items.asm:70-93), which is also our `SM_ITEM_*` numbering
(R core/smgen/sm_world_gen.h:8-30) and the order of the vanilla item PLMs: `item = (plm - base) / 4` with base
`0xEED7` (visible), `0xEF2B` (chozo, +`0x54`) or `0xEF7F` (hidden, +`0xA8`) (R core/smgen/sm_patch.c:35-63). The item at
a partner's location is read from the running ROM: the PLM word at `SM_LOCS[sm_loc_index(id)].addr`
(R core/smgen/sm_world.h:19-36).

What the pickup routines do (vanilla bank `$84`, addresses from B items.asm:70-93), so a received item behaves like an
own pickup:

| Item | Routine | Effect |
|---|---|---|
| Equipment (Varia, Spring, Morph, Screw, Gravity, Hi-Jump, Space Jump, Bombs, Speed) | `$84:88F3` | ORs the bit into collected `$09A4` and equipped `$09A2`; suit palettes follow `$09A2` |
| Beams (Charge, Ice, Wave, Spazer, Plasma) | `$84:88B0` | collected `$09A8`, equipped `$09A6`, Spazer/Plasma exclusion, beam graphics reload (`$90:AC8D`, the call R core/gen/smz3_rom.c:110-120 also uses) **(confirm the exclusion step)** |
| Grapple, X-Ray | `$84:891A`, `$84:8941` | as equipment, plus the HUD item icon |
| Energy tank | `$84:8968` | `$09C4` += 100 and energy refilled |
| Reserve tank | `$84:8986` | `$09D4` += 100; reserve mode set to auto if it was off **(confirm)** |
| Missiles, Supers, Power Bombs | `$84:89A9`, `$89D2`, `$89FB` | max and current += 5 (`$09C8/$09C6`, `$09CC/$09CA`, `$09D0/$09CE`), HUD icon on the first pack |

With `config_multiworld` on, three other things change in the base patch, all harmless for co-op:
`CLIPLEN` makes every item box closable after `$20` frames instead of `$168` (B randopatches/nofanfare.asm:266-280);
`init_randolive` clears `$70:3000-$318F` at new files (B randolive.asm:4, 106-119; introskip.asm:34); and the custom
item PLMs `$EFE0-$EFE8` read their item from the multiworld table (B items.asm:335-363), but SM-alone seeds place only
vanilla PLMs (R core/smgen/sm_patch.c:130-132).

### 1.2 SMZ3: the combo queue

Same layout, one bank up, read by **both** games:

| What | Where | Source |
|---|---|---|
| Switch | `config_multiworld` `$F47000` = 1 in every SMZ3 seed | C config.asm:7; R core/gen/smz3_patch.c:104 |
| Entries | SRAM `0x4000 + 4*k`: word player id, word item id in SMZ3 numbering (ALttP `$00-$AF`, SM `$B0-$C4`, custom `$C5+`: boss tokens, maps, keycards `$D0-$DF`) | C sram.asm:43-46; C sm/items.asm:87-163 |
| Pointers | read `0x4600`, write `0x4602`, saved `0x4604` | C sram.asm:44-46 |
| Init | at boot and new game, `mw_init` clears `0x4000-0x4FFF` when the seed data at SRAM `0x46A0` differs from the ROM's | C multiworld/multiworld.asm:4-44; C common.asm:86; C sm/newgame.asm:79 |
| SM side | `$0998 == 8`, all pending entries at once (C sm/multiworld.asm:80-131). SM items through the vanilla routines with box `$5D` (C sm/multiworld.asm:41-60, sm/items.asm:857-864); ALttP items into the ALttP item buffer with progressive resolution (`check_upgrade_item_long`) and box `$5D` (C sm/items.asm:890-905, 1187-1202); keycards and map markers as events (C sm/items.asm:754-810) |
| ALttP side | gated like S2 §3 (module 07/09, submodule 0, `$02E4`, `$03EF`, `$5D` list, 10 frames), one item per pass, `Link_ReceiveItem` with the "received from" dialog; SM items go to the SM item buffer (C z3/multiworld.asm:102-208; hooks C z3/randomizer/hooks.asm:2690-2693; C z3/items.asm:11-130) |
| Names | player table at PC `0x385000 + id*16` (C multiworld/multiworld.asm:83-84). Row 0 is the player, row 1 "Tracker" today (R core/gen/smz3_patch.c:76-88) |
| Item of a location | word at PC `0x386000 + id*8 + 2`; SM ids are the bit index, ALttP ids start at 256 (R core/gen/smz3_patch.c:506-524; C sm/items.asm:676-707) |

The ALttP-alone hook (`z3_rom_coop_hooks`, `$7F7740/41`, R core/z3gen/z3_rom.c:572-612) is not used in SMZ3: the combo
gives ALttP items through the same queue, with its own gate.

Dungeon items in the table are the generic `Key`/`BigKey`/`Map`/`Compass` when they sit in their own dungeon
(R core/gen/smz3_patch.c:495-504). A partner receiving them elsewhere would get the wrong dungeon's item, so the client
converts them as `item_for` already does for ALttP alone (R core/coop/smz3_coop.c:84-97): maps, compasses and big keys
to the dungeon-specific ids, small keys through the shared counts (S2 §2), never through the queue.

### 1.3 When the client writes the queue

- The ROM gates; the client only appends. It writes the 4-byte entry at `base + 4*WPTR`, then `WPTR + 1`, between
  frames (the host runs `smz_coop_frame` after a frame, so the ROM never sees half an entry).
- Not before the ROM initialised the queue: SM alone, `0x26FE == $CAFE` and the tracker `started`; SMZ3, the 0x50 bytes at
  SRAM `0x46A0` equal the seed data the patch wrote (R core/gen/smz3_patch.c:91-97). Otherwise `mw_init` would wipe them.
- **Hold** an item while its location's PLM is alive in the current room: any PLM slot with an item PLM id
  (`$EED7-$EFCF` vanilla, `$EFE0/$EFE4/$EFE8` custom) in `$1C37 + 2i` and room argument `$1DC7 + 2i` equal to the
  location id **(confirm the PLM table base `$1C37`, 40 slots; `$1DC7` is the one B uses)**. If the player touches it
  meanwhile, the pickup is their own: the tracker sees the bit, the location is already known, nothing is sent, the held
  give is dropped. When the PLM is gone (room left), the give goes out.
- Ceiling: the ROM never wraps the pointers, entries stop at `0x5FF/0x45FF` (384 entries). SM has 100 locations and SMZ3
  about 320, so one run fits; the client refuses to write past 383.
- Rupees: in SMZ3 with shared rupees a partner's rupee item is not enqueued (the finder's delta carries it), as for
  ALttP alone (R core/coop/smz3_coop.c:252-253).
- Optional, soft: hold while the player is in a boss room, so a box does not pop up mid-fight (rooms in §3.2). The SMZ3
  multiworld does not do this, and items given mid-fight do no harm.

### 1.4 Reloads and restarts: a shadow of the queue

The queue entry has no room for a location id (the player and item words are both shifted into table indexes,
B multiworld.asm:97-134, 210-251). The client keeps a byte per entry, `loc of entry k`, in free SRAM next to the queue,
so it survives the app, the emulator and save files that travel with the run:

- SM alone: `0x3200 + k` (free: the queue ends at `0x2FFF`, randolive at `0x318F`, stats live at `0x1400-0x1CFF`,
  B randopatches/credits.asm:680-714).
- SMZ3: `0x5000 + 2*k` (a word: ALttP ids pass 255). No combo source touches `$A2:7000-$7FFF`; the sent list starts at
  `0x4700` and grows only for items owned by another world, which co-op seeds never place. **(confirm the combo
  header's SRAM size covers `0x5FFF`; it must be at least 32 KB for `0x4600` to exist)**.

Rule after any start or reload: entries `[RPTR, WPTR)` will be given again by the ROM; their locations are not enqueued
again and their flags are set once given (§2). A partner location from the room's set with its bit clear and no entry
in the shadow is enqueued.

Own items lost by a death (picked up after the last save) are not given back: the location is already in the room's set,
the item is back on the map, the player takes it again as in solo play, and the client sends nothing. (The alternative,
re-enqueueing own lost items, is a room option for later.)

## 2. The location flag

| What | Live (SM running) | Parked | Source |
|---|---|---|---|
| Item bit of location id `n` | `$7ED870 + n/8`, mask `1 << (n%8)` | SM alone: save slot + `0xB0` (slot from `0x1FEC`, `0x65C` per slot; Map Rando `0xA00`); SMZ3: SRAM `0x20C0` | R core/smz3_state.c:42-50, 139-151 |

The tracker reads it this way already (`smz3_location_cleared`, R core/smz3_state.c:139-151; `smz3_locations` addr/flag,
R core/smz3_locations.c:5-104). For SM, the co-op block is the save-slot image `$7ED7C0-$7EDE1B` (the slot copies it
whole, R core/smz3_state.c:42-43, so an offset is the same in WRAM and in a slot): location bits are offsets `0xB0-0xEF`.

Writing the flag:

- Only while SM runs (`$0998 == 8` alone; `smz3_current_game == METROID` and `$0998 == 8` in SMZ3).
- Not while the location's PLM is alive (§1.3).
- The flag is set when the ROM has given the entry (`RPTR` passed it), not when it is enqueued: a reload that rewinds
  `RPTR` (§0.4) also rewinds the bit, and both come back together.
- SMZ3, the game not running: hold. The parked SM block sits in the SM save slot (`0x2010-0x266B`), which has a checksum
  the ROM fixes at each switch (C sm/transition.asm:86; C z3/transition.asm:405-420), and the player cannot reach an SM
  location from Hyrule anyway. The same holds the other way for ALttP flags while SM runs: ALttP rooms are parked at
  SRAM `0x0000-0x02FF`, outside the buffers the combo copies (C sm/transition.asm:230-285). This replaces PLAN_COOP §5's
  "written wherever smz3_state says it is now": items go through the queue at any time, flags wait for their game.

## 3. Shared state

Offsets are into the `$7ED7C0` slot image (`o`), so WRAM is `0xD7C0 + o` and the SM-alone slot is `slot + o`.
Rules as in S2: **loc** (travels as the location check, given by the ROM), **OR**, **per** (never sent), **never**.
"Write" is the extra condition beyond the general one (SM running, `$0998 == 8`).

### 3.1 Inventory, tanks, ammo

| Address | What | Rule | Notes |
|---|---|---|---|
| `$09A2` / `$09A4` | equipped / collected items (`0x0001` Varia, `0x0002` Spring, `0x0004` Morph, `0x0008` Screw, `0x0020` Gravity, `0x0100` Hi-Jump, `0x0200` Space Jump, `0x1000` Bombs, `0x2000` Speed, `0x4000` Grapple, `0x8000` X-Ray) | loc | Equipped is the player's own choice (pause menu): per. Collected only changes through pickups. R core/ui/smz3_route.c:12-15 |
| `$09A6` / `$09A8` | equipped / collected beams (`0x1000` Charge, `0x0001` Wave, `0x0002` Ice, `0x0004` Spazer, `0x0008` Plasma) | loc | equipped per player **(confirm bit values)** |
| `$09C4`, `$09D4` | max energy, max reserve | loc | +100 per tank. Never `max` (§0.3). R core/smz3_inventory.c:58-59 |
| `$09C8`, `$09CC`, `$09D0` | max missiles, supers, power bombs | loc | +5 per pack. R core/ui/smz3_route.c:10 |
| `$09C2`, `$09D6`, `$09C6`, `$09CA`, `$09CE` | current energy, reserve energy, current ammo | per | |
| `$09C0`, `$09D2` | reserve mode, HUD selection | per | |

### 3.2 Events, bosses, doors, maps

| Offset (`$7ED7C0`+) | Address | What | Rule | Write / side effects |
|---|---|---|---|---|
| `0x60` bit 0 | `$7ED820` | event 0: Zebes awake (B wake_zebes.asm sets it early) | OR | none |
| `0x60` bits 1-5 | `$7ED820` | events 1-5: Mother Brain's glass, the four Zebetites (numbering from C config.asm:27-29: `$03C0` = the four statues, `$0400` = Tourian open) | per | Tourian is each player's own final fight |
| `0x60` bits 6-7, `0x61` bits 0-2 | `$7ED820-21` | events 6-9: Phantoon, Ridley, Draygon, Kraid statues grey; event `$A`: Tourian entrance unlocked | OR | A statue already grey skips its cutscene; consistent with shared bosses |
| `0x61` bits 3-5 | `$7ED821` | events `$B` Maridia tube broken, `$C` Lower Norfair acid lowered, `$D` Shaktool's path **(confirm)** | OR | room state picked at room load: no change until the player re-enters |
| `0x61` bit 6 | `$7ED821` | event `$E`: Zebes timebomb set | never | starts each player's escape; the run-end check reads it (R core/smz3_state.c:79-84) |
| `0x61` bit 7, `0x62` | `$7ED821-22` | event `$F` critters, `$10`-`$13` Tourian metroid rooms **(confirm)** | per | |
| `0x68-0x6F` | `$7ED828 + area` | boss bits: 1 area boss, 2 mini-boss, 4 torizo. Crateria `4` Bomb Torizo; Brinstar `1` Kraid, `2` Spore Spawn; Norfair `1` Ridley, `2` Crocomire, `4` Golden Torizo; Wrecked Ship `1` Phantoon; Maridia `1` Draygon, `2` Botwoon | OR, except Tourian (`$7ED82D`) and Ceres (`$7ED82E`): never | **Hold while the player is in that boss's room** (Bomb Torizo `$9804`, Spore Spawn `$9DC7`, Kraid `$A59F`, Crocomire `$A98D`, Golden Torizo `$B283`, Ridley `$B32E`, Phantoon `$CD13`, Botwoon `$D95E`, Draygon `$DA60`, room pointer `$079B` **(confirm the room ids)**). Shared Phantoon powers the Wrecked Ship from the next room load. Bits: R core/ui/smz3_counters.c:47-50, core/ui/smz3_tracker.c:31-46 |
| `0x70-0x71` | `$7ED830-31` | SMZ3 keysanity keycards (events `$80-$8F`) | loc (they are items); OR as repair | C sm/items.asm:775-784; R core/ui/smz3_tracker.c:239-244 |
| `0x72` bits 0-3 | `$7ED832` | SMZ3 boss tokens Kraid, Phantoon, Draygon, Ridley | OR | read by the ALttP side for crystals and goals (C z3/randomizer/pendantcrystalhud.asm:622-640, goalitem.asm) |
| `0x74-0x75` | `$7ED834-35` | SMZ3 map markers (events `$A0+`) | OR | C sm/items.asm:787-800 |
| `0xB0-0xEF` | `$7ED870-$7ED8AF` | location bits | loc | §2 |
| `0xF0-0x12F` | `$7ED8B0-$7ED8EF` | doors opened (bit = door PLM argument): coloured doors, grey boss doors | OR | Door PLMs in the current room are already spawned: a door the partner opened still looks closed and opens normally. No dupes, nothing to hold |
| `0x148-0x14F` | `$7ED908 + area` | map station used | OR | The pause map of the current area also reads a live copy loaded on area entry (`$0789` **(confirm)**): write it too when `area == $079F`, or accept that the map appears on the next area load |
| | `$7ECD52` and the per-area explored maps | explored tiles | per | room option later (OR would reveal the partner's path) |
| | `$7ED914-$7ED91B`, `$0952` | save station, load area, save slot | per | |

Nothing in this table needs the ROM to redraw anything except `$0789`. Events and boss bits are only read when a room
loads, which is why the boss-room hold is the only room condition.

### 3.3 SMZ3: where each block lives while the other game runs

| Block | SM running | ALttP running | Source |
|---|---|---|---|
| Current game | SRAM `0x33FE` = `$FF` | `0x00` | R core/smz3_state.c:52-63; C sram.asm:1 |
| SM equipment, ammo, events, bosses, keycards, tokens (`$7ED7C0-$7ED83F`) | WRAM | SRAM `0x3900-0x397F` (`SRAM_SM_ITEM_BUF`), written back to the slot on ALttP save or switch | C sram.asm:11; C z3/transition.asm:387-420; C z3/items.asm:11-130 |
| SM location bits, doors, map stations | WRAM | SRAM slot `0x2010 + o` (`0x20C0`, `0x2100`, `0x2158`) | R core/smz3_state.c:10, 139-151 |
| ALttP items `$7EF300-$7EF3FF` | SRAM `0x3B00-0x3BFF` (`SRAM_ALTTP_ITEM_BUF`), copied to `0x0300` on SM save | WRAM `$7EF300` | C sm/transition.asm:201-285 |
| ALttP rooms and overworld `$7EF000-$7EF2FF` | SRAM `0x0000-0x02FF` | WRAM | R core/smz3_state.c:121-137 |
| ALttP small keys `$7EF4E0` | SRAM `0x3F50` | WRAM | C sram.asm:29; R core/ui/smz3_tracker.c:229-237 |

Consequences for co-op: items never need the parked copies (the queue writes the right buffer, in either game); OR
flags and key counts of the game not running wait for it to run (§2). One side note for the tracker: while SM runs,
ALttP crystals and items are newest in `0x3B00+`, not `0x0300+` (R core/ui/smz3_tracker.c:74 reads `0x37A`).

### 3.4 Map Rando

Not covered by this design. Map Rando ROMs carry none of B's multiworld code (no hook at `$82:8BB3` in
vendor/maprando/patches/src), use `0xA00`-byte save slots (R core/smz3_state.c:42-50) and items that do not exist in
vanilla (split Speed Booster). Co-op there needs a ported queue handler in Map Rando's free space and its own item
table; it is a later phase.

## 4. Safe moment

- SM: `$0998 == 8` (main gameplay). It excludes door transitions, pause (`$0C-$12`), death and the loading states; the
  repo already gates SM writes on it (R core/ui/smz3_tracker.c:57-61). The queue handler gates itself on the same value.
- Item boxes run inside the main gameplay routine and stop the game while open, as on an own pickup; the client may still
  write flags then (the frame counter does not move, nothing reads them).
- No settle frames are needed for flags in SM: they are read only at room load. The ALttP side of SMZ3 keeps S2 §3,
  which the combo enforces itself for queued items.

## 5. The Samus puppet (later phase, feasibility)

| Need | SM | Notes |
|---|---|---|
| Position | `$0AF6` x, `$0AFA` y (pixels in the room) | screen position = minus the layer 1 scroll (`$0911`, `$0915`) **(confirm)** |
| Room, area | `$079B` room pointer, `$079F` area | R core/ui/smz3_counters.c:86 uses `$079B` |
| Pose | `$0A1C` pose, `$0A1E` facing and movement type, `$0A96` animation frame **(confirm)** | the message gets pose + frame, as ALttP's carries `$0100` |
| Drawing (B) | Samus's spritemaps from her pose tables (bank `$92`), placed through the game's OAM routine; her tiles are DMA'd every frame into the first rows of sprite VRAM **(confirm)** | the partner needs its own tile area: rooms load enemy tiles into the rest of sprite VRAM, so the free space depends on the room and must be measured per room, as S3 did for the follower cells |
| Palette | Samus uses one sprite palette chosen from `$09A2` (suit) | same limit as S3: the puppet has the local Samus's colours unless a room leaves a sprite palette free |
| Skins | our sprite packs patch the SM Samus graphics (B sprite/*.asm, Artheau's engine) | as in ALttP, the puppet would wear the local skin |
| Fallback (A) | overlay drawn by the frontend from the partner's pack | always possible; Samus has many more poses than Link (spin, morph, shinespark), so the atlas would cover standing, running, jumping, spin and morph only |

Shown when both players are in SM, at `$0998 == 8`, with the same `$079B`. Recommendation: spike B on one room with
spare enemy VRAM (Landing Site) before deciding. The main risk is how much sprite VRAM each room leaves free; the drawing itself uses the game's own tables.

## 6. Implementation plan for `core/coop`

Same shape as the ALttP code: one shared C module, events over the existing poll, items through the ROM.

**ROM (generators, co-op runs only):**

- `int sm_rom_coop(uint8_t *rom, const char names[4][24])` in `core/smgen/sm_patch.c`: `put16(rom, 0x277F00, 1)`, and
  rows 1-4 of the player table at `0x1C5000 + 16*row` with `write_player_name` (12 characters, centred, upper case). No
  code. Names known at start are written; seats that join later show as `PLAYER n`.
- `int smz_rom_coop_names(uint8_t *rom, const char names[4][24])` in `core/gen/smz3_rom.c`: the same rows at `0x385000`
  (row 1 is "Tracker" today; co-op ROMs replace it), then `smz_rom_checksum`.
- `pc_main.c:2346` accepts `SMZ_MODE_SM` and `SMZ_MODE_SMZ3` in `COOP_SLOT` with these calls instead of
  `z3_rom_coop_hooks`.

**Client (`core/coop/`):**

- `smz3_coop.h`: `smz_coop_reset` takes the mode (`SMZ_MODE_*`); `smz_coop_frame` takes the save RAM too:
  `void smz_coop_frame(SmzCoop *c, uint8_t *wram, size_t wl, uint8_t *sram, size_t sl, const SmzTracker *t)` (one caller,
  `frontends/pc/pc_coop.c:169-174`). New fields:
  `int mode; uint8_t sm_room[SMZ_COOP_SM_BLOCK], sm_base[SMZ_COOP_SM_BLOCK];` (`SMZ_COOP_SM_BLOCK 0x150`, the slot
  image up to the map stations), `int q_rptr;` (last read pointer seen, to notice a rewind), and the pending gives keep
  their location (`give_loc`) for the hold rule.
- New `core/coop/smz3_coop_sm.c`, static helpers in the style of `smz3_coop.c`:
  - `sm_loc_flag(j, &bit)`: `0xB0 + addr`, `flag` from `smz3_locations[j]`; `sm_loc_id(j) = addr*8 + ctz(flag)`.
  - `sm_or_mask(o)`: the OR rows of §3.2 (events 0, 6-`$D`; bosses except `0x6D`/`0x6E`; tokens and markers in SMZ3;
    doors; map stations).
  - `sm_item_for(c, j)`: SM alone, the PLM word at `SM_LOCS[sm_loc_index(id)].addr` in `c->rom` → 0-20; SMZ3, the word at
    `0x386000 + id*8 + 2` (ALttP ids through a generated map, below), with the dungeon conversion of `item_for`.
  - `sm_safe_now(w)`: `$0998 == 8`. `sm_plm_live(w, id)`: the PLM scan of §1.3. `sm_in_boss_room(w, area)`.
  - `queue_push(c, sram, seat, item, loc)`: layout `{0x2000, 0x2600, 0x2602, 0x3200, 1}` alone,
    `{0x4000, 0x4600, 0x4602, 0x5000, 2}` SMZ3; checks the init marker, the 384 ceiling and the hold; writes entry, shadow,
    then `WPTR`.
  - `sm_scan`: like `scan`, over the SM block (`kind "mflag"`), location checks for `SMZ3_GAME_METROID` too.
  - `sm_apply`: at the safe moment, OR the room's bits (boss rows held in their room); for every shadow entry below
    `RPTR` whose location bit is clear and whose PLM is not live, set it; detect a rewind (`RPTR < q_rptr`) and skip
    re-enqueueing `[RPTR, WPTR)`.
  - `smz_coop_frame` dispatches by mode and, in SMZ3, by `smz3_current_game`: ALttP running → the existing `scan`/`apply`
    minus the `$7F7740` give (items go to the queue); SM running → `sm_scan`/`sm_apply`; either way `queue_push` for
    partner items of both games.
- `partner_loc` keeps its shape: known → item → give list with its location; the give list drains into `queue_push`
  instead of `$7F7740` for SM and SMZ3. The notice text uses the SM item names for ids `$B0+` / SM alone.
- Events: `{"t":"mflag","o":..,"m":..}` for the SM block (server merges it like `flag`, a separate map); `loc` is
  unchanged (the location index is already game-independent). `smz_coop_where` reports game 2, area `$079F`, room
  `$079B`, x `$0AF6`, y `$0AFA` while SM runs.
- `tools/coop/gen_smz3_locmap.py` → `core/coop/smz3_coop_smz3map.c`: per `smz3_locations` entry, its SMZ3 location id
  (`0x386000` row) and dungeon, matched by name against `core/gen/smz3_world_gen.c` like `gen_z3_locmap.py`. SM alone
  needs no table (§0.6).

## 7. Open questions

1. Combo SRAM size: does the combo header give at least 32 KB, so the shadow at `0x5000-0x52FF` exists and is saved by
   every frontend (PC, Android `writeMemory`, 3DS `Memory.SRAM`)? If not, the shadow moves to a host file next to the
   run (`runs/slot<COOP_SLOT>.coop`).
2. Own items lost to a death: re-collect by hand (this design) or re-give them through the queue (a room option)?
3. Boss sharing: OR as above, or per player (each fights every boss, only the items are shared)? OR is consistent with
   ALttP, where boss room bits are shared.
4. Item boxes mid-fight: accept them as the SMZ3 multiworld does, or the soft boss-room hold of §1.3?
5. The **(confirm)** addresses (PLM table base, `$0789`, event numbers past `$A`, boss room ids, puppet bytes) are checked
   against the disassembly before any code uses them.

## 8. As built (phase 4, Super Metroid alone)

Decisions taken: items lost to a death are picked up again by hand; bosses are shared (OR, held while in that boss's
room); item boxes may open mid-fight, as in the SMZ3 multiworld. `core/coop/smz3_coop_sm.c` does §1.1, §1.3, §1.4, §2
and §3.2 (events, bosses, doors, map stations); `sm_rom_coop` (core/smgen/sm_patch.c) turns the queue on and writes the
seats' names; the server merges `mflag` like `flag` into its own map and sends it as `state.mflags`. Map Rando runs
refuse co-op. No Samus puppet yet.

### SMZ3 (phase 5)

- `core/coop/smz3_coop_smz3.c` does §1.2, §1.4 and §2 for SMZ3: partner items of both games go into the combo's queue
  (SRAM `0x4000`, pointers `0x4600`/`0x4602`) as `{seat + 1, item}`, once the seed data at `0x46A0` matches the ROM's
  (`0xFF50`, 0x50 bytes). The item is the word at `0x386000 + id*8 + 2`; `tools/coop/gen_smz3_locmap.py` writes
  `core/coop/smz3_coop_smz3map.c` (tracker location to SMZ3 id, and each dungeon's map, compass and big key ids, since
  the patch writes a dungeon's own items as the generic ones). Small keys never go through the queue: in seeds without
  keysanity they are the generic key in their own dungeon, with keysanity the dungeon's key anywhere (also in Super
  Metroid locations); both travel as the shared counts of S2 §2, read and written while ALttP runs. Shared rupees travel
  as deltas, so rupee items are not queued.
- The shadow is a word per entry at SRAM `0x5000`: the combo's header asks for 32 KB of save RAM (`$FFD8 = 5` in the
  ROMs our generator writes), and no combo source uses `$A2:7000-$7FFF`.
- Flags follow `smz3_current_game`: while ALttP runs, the ALttP OR bits, keys and rupees of S2 (with its safe moment)
  and the flags of given ALttP locations (held while Link is in that room or overworld area); while Super Metroid runs,
  the `mflag` bits (plus SMZ3's keycards `0x70-0x71`, boss tokens `0x72` and map markers `0x74-0x75`) and the bits of
  given SM locations (held while the item's PLM is alive). Neither game's parked block is ever written.
- The ROM gets the seats' names in rows 1-4 of the player table at `0x385000` (`smz_rom_coop_names`, core/gen/smz3_rom.c;
  row 1 was "Tracker"), then its checksum. `config_multiworld` is already on in every SMZ3 seed.
- The server takes `smz3` rooms; a create or join without a game (what SMZ3 clients send) is SMZ3. Rooms use the default
  SMZ3 settings with the room's seed.
- No puppet in SMZ3: the ALttP puppet's ROM code is written for the ALttP-alone layout, and `$7F7700` holds Super Metroid
  data while SM runs. Hosts draw it only in ALttP alone.

