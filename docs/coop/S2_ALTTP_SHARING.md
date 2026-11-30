# S2: ALttP save block for co-op ($7EF000-$7EF4FF)

Read-only spike. Sources and the prefixes used in citations:

- **Z** = `vendor/z3randomizer` at `dcb0a2b`, the commit our standalone base patch is built from (`tools/z3/build_z3_ips.sh:9`). Labels are JP-ROM addresses.
- **C** = `vendor/SMZ3Randomizer/alttp_sm_combo_randomizer_rom/src` (the combo ROM; its ALttP side is an older z3randomizer fork in `C/z3/randomizer`).
- **V** = snesrev/zelda3 `src/` (vanilla behaviour, US addresses in the `// 8xxxxx` comments).
- **R** = this repo (the repository root).

Where the randomizer changes vanilla, the randomizer wins.

## 0. Findings that change the plan

1. **`max` is wrong for anything progressive or counted.** The randomizer works out a progressive item from the player's *current* level: the sword from `HighestSword` (Z newitems.asm:722-733), the shield from `HighestShield` (:735-746), mail from `HighestMail` (:748-758), gloves from `$7EF354` (:762-767), magic from `$7EF37B` (:714-720). The combo ROM uses `$7EF359`, `$7EF416` bits 6-7, `$7EF35B` and `$7EF354` (C z3/randomizer/newitems.asm:529-583). Suppose two players pick up two different progressive swords at about the same time. Each goes from level 1 to 2, `max` gives 2, and one sword is lost. The same happens with heart containers, heart pieces, capacity upgrades, `GoalCounter` and `TotalItemCounter`. These need a new rule, **cnt**: an event `{+n, cause = location id}` that the server dedupes by location.
2. **Chests can be duplicated.** `OpenChestForItem` never checks whether the chest's bit is already set before giving the item (V dungeon.c:5704-5790). A chest the partner opened in the room you are standing in is still drawn closed, and opening it gives the item a second time. Dedupe by location (cnt) covers this.
3. **`$7EF36F` is not a counter we can share.** It is a live copy of the current dungeon's count and holds `$FF` on the overworld (V overworld.c:428, hud.c:1354). See §2.
4. **The draft table is missing rows that matter.** `$7EF379` (ability flags) is missing, so remote boots would not dash and remote flippers would not swim. `$7EF410-411` (NPC location flags) is missing, so NPC items could be taken twice. Also missing: `$7EF300-$7EF33F`, `$7EF390` (item limits), `$7EF418` (goal counter), `$7EF423` (completionist goal), `$7EF472` (dungeon prizes), and `$7F64B8` (shop and take-any purchases, outside the block).
5. **Some room and overworld bits go down legitimately (the water bits).** The floodgate and Swamp water bits are reset on purpose (Z floodgatesoftlock.asm:4-24). OR would undo that reset and defeat the softlock fix, so these bits are masked out and kept per player.
6. **The ROMs already have code that gives the player an item.**
   - Standalone: a mailbox at `RxBuffer $7F5300` / `RxStatus $7F537F` → `PollService` → `Link_ReceiveItem` (Z servicerequest.asm:1-16, 95-118). It is called from `OnDrawHud` (Z events.asm:14-19). That HUD path also runs in module 0E, during text boxes (V messaging.c:291-293), so the mailbox has no gate of its own.
   - Combo: a gated queue `SRAM $A26000` (C z3/multiworld.asm:102-176), switched off unless `config_multiworld $F47000` is set (C config.asm:5-9).
   - The repo already installs its own frame hook, gated on module 07/09 (R core/z3gen/z3_rom.c:546-571, core/gen/smz3_rom.c:121-140). That hook is the right place to add gfx/palette reloads, and optionally `JSL Link_ReceiveItem` (Z vanillalabels.asm:66, `$87999D`).

## 1. Merge table

Rules used in the table:

- **OR**: a local 1→0 is never sent, and the merged value is written back.
- **max**: the byte never goes down, and `max` is safe for it.
- **cnt**: an event `{+n, cause=location}`, deduped on the server, applied once per client (§0.1).
- **delta**: rupees only, no dedupe.
- **key**: see §2.
- **sel**: a per-player selection byte, written only on a remote *gain* and only when it is 0.
- **per**: per player, never sent.
- **never**: never sent and never written.

"Down?" means the byte can go down in normal randomizer play.

**Write moment for every row:** only at the safe moment in §3. HUD fixes are in §4.

### Rooms and overworld

| Address | What | Rule | Down? (why) | Writing from outside: side effects → fix |
|---|---|---|---|---|
| $7EF000-$7EF24F | One word per room ($128 rooms). High byte `dddd b k u t`: doors, boss/HC, key, 2nd key, chest4/floor. Low byte `s e h c qqqq`: chests 3-0, quadrants (Z sram.asm:14-45) | OR on mask `$FFF0`; quadrants `$000F` per | Only the water bits below. **But** `Dung_SaveDataForCurrentRoom` *assigns* the current room's word from the live copies on every room exit or stairs (V dungeon.c:8059-8064, called at 2059/2099/2142/7972/8056) | The live copies are `$0400` (doors, &F000), `$0402-$0403` (=(save&$FF0)<<4) and `$0408` (quadrants), loaded at V dungeon.c:3724-3728. **Fix:** never write the word of the room you are in (`$1B!=0 && $A0==room`); hold it until `$A0` changes. Writing `$0402` would not redraw anything. In ALttP alone the partner's chests and doors in your current room open in front of you (§6); in SMZ3 they keep their old look until you leave. Re-opening it is deduped by cnt |
| room `$10B` lo bit 7, `$28` hi bit 0, `$37` lo bit 7, `$35` lo bit 7 | Dam and Swamp water state | per (masked out of the OR) | **Yes**: FloodGateReset clears them (Z floodgatesoftlock.asm:9-24). Vanilla does the same at V overworld.c:893-897 and messaging.c:1001-1005 | With OR the water would come back drained after a reset (softlock fix bypassed) |
| $7EF250-$7EF27F | unused room slots (Z sram.asm:17) | never | n/a | n/a |
| $7EF280-$7EF33F | OW event byte per area **incl. special areas $80-$BF** (pedestal `$7EF300`, V variables.h:1062, overworld.c:444). Bits `- i o - - - b -` (Z sram.asm:55-69) | OR | Only water: `$7EF2BB` bit 5, `$7EF2FB` bit 5 (Z floodgatesoftlock.asm:9-10) → per | The current area's sprites and overlays are already loaded. In ALttP alone the partner's item sprite goes away and an event overlay or bombed entrance is drawn at once (§6); in SMZ3 a free-standing item the partner took stays visible (deduped by cnt) and overlays appear on the next load |

### Equipment

| Address | What | Rule | Down? (why) | Writing from outside: side effects → fix |
|---|---|---|---|---|
| $7EF340 | bow 1/2, silvers 3/4 | sel, derived from `$7EF38E` | **Yes**: 2↔1 and 4↔3 with arrows (V hud.c:1425-1432); silver swap in the menu (Z inventory.asm:41-55); restricted silvers on death (Z darkworldspawn.asm:146-152) | Remote bow: if 0 → 1 (2 if arrows). Remote silvers: 1/2 → +2 unless `SilverArrowsUseRestriction` (Z newitems.asm:278-283). Then `$0202|=$80` (§4) |
| $7EF341 | boomerang 1/2 | sel (ownership in `$7EF38C` bits $80/$40) | **Yes**: Y swap (Z inventory.asm:36-38) | `$0202|=$80` |
| $7EF342 | hookshot | max | no | `$0202|=$80` when `$0202` was 0 |
| $7EF343 | bombs held | per (room option: delta, clamped to `kMaxBombsForLevel`, V hud.c:1442-1444) | yes (use) | Menu slot owned iff ≠0 (V hud.c:567). Ownership flag is `$7EF38D` bit 1 (OR) |
| $7EF344 | mushroom 1 / powder 2 | sel (`$7EF38C` $20/$10/$08) | **Yes**: the witch sets 0 (V sprite_main.c:5873-5874); Y swap (Z inventory.asm:62-64) | Fill only on a remote gain, never "if 0", or giving the mushroom to the witch would bring it back |
| $7EF345-$7EF34B | fire rod, ice rod, Bombos, Ether, Quake, lamp, hammer | max | no | Lamp in a dark room: lit from the next room load (accepted) |
| $7EF34C | shovel 1, flute 2, flute active 3 | sel (`$7EF38C` $04/$02/$01) | **Yes**: Y swap 1↔2/3 (Z inventory.asm:69-85) | If the byte is ≥2 and `$7EF38C&1` → 3 (UpgradeFlute, Z inventory.asm:450-453) |
| $7EF34D, $7EF34E | net, book | max | no | n/a |
| $7EF34F | selected bottle 1-4 | per; set to the first owned slot if 0 when a bottle arrives | changes with the menu | Old-style menu owns the bottle slot iff ≠0 (V hud.c:565-567); Hud_Init repairs it on open (V hud.c:511-518) |
| $7EF350-$7EF353 | Somaria, Byrna, cape, mirror (1 scroll, 2 mirror) | max | no | n/a |
| $7EF354 | gloves | **cnt** (progressive from the current byte, Z newitems.asm:762-767) | no | Glove colour: `Palette_ArmorAndGloves $9BEDF9` (Z vanillalabels.asm:117), or wait for the next area load (V load_gfx.c:1734,1747) |
| $7EF355 | boots (menu only) | max | no | **Also needs `$7EF379` bit $04** (Z sram.asm:104; V misc.c:730-731) |
| $7EF356 | flippers | max | no | **Also needs `$7EF379` bit $02** (V misc.c:730-731) |
| $7EF357 | moon pearl | max | no | **Accepted quirk:** a Dark World bunny stays a bunny until the next overworld load or death (`AdjustLinkBunnyStatus`, V overworld.c:422,507-509; messaging.c:781). The own pickup clears it at V misc.c:728-729 |
| $7EF358 | unused | never | n/a | n/a |
| $7EF359 | sword | **cnt** for progressive, max for fixed swords (Z newitems.asm:580-585) | no in our seeds. The classic smith's `$FF` (V sprite_main.c:10160) only happens when `SmithItemMode=0`, i.e. no swords in the pool (R core/z3gen/z3_rom.c:429) | Blade tiles in `$7E9000` are decompressed only at file load (V misc.c:555) and on the game's own item receipt (V misc.c:795-798). **Fix:** hook calls `DecompSwordGfx $80D308` + `Palette_Sword $9BED03` (Z vanillalabels.asm:21,115). The palette alone also reloads on every dungeon/OW load (V load_gfx.c:1732,1746) |
| $7EF35A | shield | **cnt** (Z newitems.asm:735-746; combo counts in `$7EF416` bits 6-7) | **Yes**: Pikit / Like-Like takes shield 1-2 (V sprite_main.c:19892-19895); killing it gives the shield back (V sprite.c:1412-1417) | Don't send the drop. Rewriting the merged value gives the shield back (accepted). **Fix:** hook calls `DecompShieldGfx $80D348` + `Palette_Shield $9BED29` |
| $7EF35B | mail | **cnt** (Z newitems.asm:748-758) | no | Palette only: `Palette_ArmorAndGloves $9BEDF9`, or the next area load |
| $7EF35C-$7EF35F | bottles: 0 none, 2 empty, 3+ contents | **cnt** on owning a bottle; contents per | Contents change (drink V player.c:2462-2498; catch V sprite_main.c:1433,11835). A slot never returns to 0 | Remote bottle → value 2 in the first slot <2 (V misc.c:850-855); set `$7EF34F` if 0. Bottle items are limited by `BottleLimit` (Z newitems.asm:705-711) |
| $7EF360-$7EF361 | rupees: goal word | **delta** (room option) | yes (spending) | `Hud_RefillLogic` moves `$7EF362` toward it every frame and clamps 0..max (V hud.c:391-407). Negative totals clamp to 0 (accepted) |
| $7EF362-$7EF363 | rupees shown | never | follows the goal | n/a |
| $7EF364-$7EF369 | compass, big key, map (word bitfields) | OR | no | Big key acts immediately (doors and chests test it on use, V dungeon.c:5080, 5716). HUD: §4 |
| $7EF36A | wishing pond (unused) | never | n/a | Dummy receipt target for many items (Z itemdatatables.asm:229, 237-258, 299-314) |
| $7EF36B | heart piece quarter 0-3 | **cnt** | **Yes**: wraps 3→0 (V sprite_main.c:6493; Z sram.asm:130) | Apply: q+1, and on 4 → q=0, `$7EF36C`+=8 |
| $7EF36C | max health | **cnt** (+8 per container or per 4th piece) | no | Hearts are drawn every frame (V hud.c:458-461,1383-1389). Optionally `$7EF372`+=8 to refill like an own pickup |
| $7EF36D, $7EF36E | health, magic | per | n/a | n/a |
| $7EF36F | current dungeon keys | never directly (§2) | alias, `$FF` outside | n/a |
| $7EF370, $7EF371 | bomb and arrow capacity | **cnt** (+5/+10 items, Z itemdatatables.asm:215-216,220-223) | no | n/a |
| $7EF372, $7EF373, $7EF375, $7EF376 | heart, magic, bomb and arrow fillers | never | consumed each frame (V hud.c:376-424) | n/a |
| $7EF374 | pendants | OR | no | n/a |
| $7EF377 | arrows held | per (room option: delta, clamped V hud.c:1447-1449) | yes | n/a |
| $7EF378 | unknown | never | n/a | n/a |
| $7EF379 | ability flags (dash $04, swim $02, …) | **OR** (missing in the draft) | no | n/a |
| $7EF37A | crystals | OR | no | n/a |
| $7EF37B | magic consumption 0/1/2 | cnt (max is fine while the pool has a single ½ magic) | no | Meter redraw needs `UpdateHUDFlag` (§4) |
| $7EF37C-$7EF389 | per-dungeon keys | **key** (§2) | yes (doors) | n/a |
| $7EF38A | unused | never | n/a | n/a |
| $7EF38B | generic keys (retro, `GenericKeys`, Z tables.asm:820-821) | **key** | yes | n/a |

### Tracking and progress

| Address | What | Rule | Down? (why) | Writing from outside: side effects → fix |
|---|---|---|---|---|
| $7EF38C | InventoryTracking low `b r m p n s k f` | OR | `k` is cleared by UpgradeFlute (Z inventory.asm:452) | Harmless: the swap tests `f` first (Z inventory.asm:75) |
| $7EF38D | InventoryTracking high `- - - - - - o q` | `o` OR; `q` (quickswap lock) per | n/a | n/a |
| $7EF38E-$7EF38F | BowTracking: $80 any bow, $40 silvers, $20 / $10 second / first progressive bow | OR | no | Each progressive bow has its own bit (Z sram.asm:180-185; newitems.asm:771-799), so OR is safe even when both players pick one up at once |
| $7EF390-$7EF39F | ItemLimitCounts | **cnt** (INC at Z newitems.asm:1020) | no | n/a |
| $7EF3A0-$7EF3C4 | unused (Z sram.asm:190) | never | n/a | n/a |
| $7EF3C5 | progress 0-3 | max | no | Standard-mode escape: if the partner rescues Zelda, your castle changes state at the next room load. Recommend Open mode for co-op, or write this only while `$1B=0` |
| $7EF3C6 | progress flags | OR | no | n/a |
| $7EF3C7 | map icon indicator | max | no | n/a |
| $7EF3C8 | starting entrance | per | n/a | n/a |
| $7EF3C9 | NpcFlagsVanilla `--dps-bh` | OR | no | n/a |
| $7EF3CA | world | never | n/a | n/a |
| $7EF3CB | unused | never | n/a | n/a |
| $7EF3CC-$7EF3D3 | follower and its position | never | n/a | n/a |
| $7EF3D4-$7EF3FE | unused, file name, `$55AA` validity | never | n/a | n/a |
| $7EF3FF-$7EF40E | GameCounter, PostGameCounter, CompassCountDisplay, unused | per / never | n/a | n/a |
| $7EF40F | Aga2Duck | OR | no | n/a |
| $7EF410-$7EF411 | **NpcFlags** (NPC item locations, Z sram.asm:240-247; npcitems.asm) | OR (missing in the draft) | no | n/a |
| $7EF412-$7EF413 | unused | never | n/a | n/a |
| $7EF414-$7EF415 | MapOverlay | OR | no | n/a |
| $7EF416 | GeneralFlags `- - h - - i - g` | bit 0 (grove item dug) OR; rest per | n/a | **Combo:** bits 7-6 are the progressive shield level (C z3/transition.asm:89-91; C z3/randomizer/newitems.asm:473) → cnt |
| $7EF417, $7EF422, $7EF46E | HighestSword, HighestShield, HighestMail | max; set together with the cnt apply | no | n/a |
| $7EF418-$7EF419 | GoalCounter (triforce pieces) | **cnt** (goal check Z goalitem.asm:80) | no | HUD: `UpdateHUDFlag` |
| $7EF41A-$7EF41F | programmable items | never | n/a | n/a |
| $7EF423-$7EF424 | TotalItemCounter | **cnt** (completionist goal, Z goalitem.asm:100-107) | Stats may DEC it (Z stats.asm:202) | HUD: `UpdateHUDFlag` |
| $7EF472-$7EF473 | DungeonsCompleted | OR (prize spawn: Z dungeondrops.asm:182-193; map: overworldmap.asm:86) | no | n/a |
| other $7EF420-$7EF49F | stats (bonks, timers, counters, StatsLocked …) | per | n/a | n/a |
| $7EF4A0-$7EF4AF | ServiceSequence | never | n/a | n/a |
| $7EF4B0-$7EF4BD, $7EF4C0-$7EF4CD, $7EF4E0-$7EF4ED | absorbed keys, locations checked, chest keys per dungeon (HUD counters, Z newhud.asm:293,326) | per | n/a | **Accepted quirk:** the dungeon x/y counters show only your own checks |
| $7EF4F0, $7EF4FE-$7EF4FF | file marker, checksum | never | n/a | n/a |

### Outside the block

| Address | What | Rule | Notes |
|---|---|---|---|
| $7F64B8-$7F6517 | PurchaseCounts: shops and take-any (Z sram.asm:392; shopkeeper.asm:406-417) | max per byte | Retro take-any items would otherwise be taken twice |
| $7F6018-$7F64B7 | pot shuffle | n/a | Our generator has no pottery option (no hit in R core/z3gen). OR if one is ever added |

**Combo, while Super Metroid runs:** the ALttP block is not in WRAM. It sits in cart SRAM offset `$000-$4FF` (`SRAM_ALTTP_START $A06000`, C sram.asm:13; the repo reads `sram[0x374]` there, R core/ui/smz3_tracker.c:38). Write it there. The current game is at `sram[0x33FE]` (`$A173FE`, C sram.asm:1). Don't write while a game switch is in progress (teleport.asm:41-54 saves, transition.asm restores).

## 2. Small keys

**Addresses**

- Current-dungeon count: `$7EF36F` (Z sram.asm:134; V variables.h:1102).
- Per-dungeon counts: `$7EF37C + i`, i = 0 sewers, 1 HC, 2 EP, 3 DP, 4 AT, 5 SP, 6 PoD, 7 MM, 8 SW, 9 IP, 10 TH, 11 TT, 12 TR, 13 GT (Z sram.asm:154-168).
- Generic count: `$7EF38B` (retro).
- Current dungeon: `$040C = 2*i`, `$FF` outside (Z ram.asm:249; R core/ui/smz3_discovery.c:23-29).
- Sewers and HC are one counter: both bytes are always written together (Z newitems.asm:555-563, inventory.asm:497-501, pendantcrystalhud.asm:137-140; vanilla maps `$040C=2`→0, V dungeon.c:6420,7904).

**How the game copies between them (standalone)**

- **Entry:** current = per-dungeon[i]. Done by LoadKeys at `$828166` and `$829A31` (Z hooks.asm:1576-1580, inventory.asm:477-484; V dungeon.c:6420,7835).
- **Exit and death:** per-dungeon[i] = current. Done by SaveKeys at `$82A0D1` and `$89F584` (Z hooks.asm:1582-1586, inventory.asm:489-502; V dungeon.c:7901-7907, messaging.c:796-797).
- **Overworld load:** current = `$FF`, or the generic count in generic mode. Done by ClearOWKeys at `$8282EC` (Z hooks.asm:1588-1589, inventory.asm:507-520; V overworld.c:428).
- **Inside a dungeon, synced at once by `UpdateKeys`** (Z pendantcrystalhud.asm:129-142):
  - key drops (`$86D192`, Z hooks.asm:559-560 → stats.asm:90-110);
  - door unlock (`$81CF67`, Z hooks.asm:1392-1393 → stats.asm:112-115; V dungeon.c:5087-5088).
- **Not synced until exit:**
  - the chest key item `$24`, which only adds to `$7EF36F` (Z itemdatatables.asm:175);
  - the falling key (V sprite_main.c:7009);
  - generic mode (UpdateKeys skips it).
- **Keysanity items `$A0-$AD`:** for another dungeon, per-dungeon[X]++; for the same dungeon, current++ and per-dungeon = current (Z newitems.asm:541-551).

**Combo**

- LoadKeys, SaveKeys and ClearOWKeys are commented out (C z3/randomizer/hooks.asm:1210-1224), so the vanilla copy on entry and exit applies.
- A keysanity key always does per-dungeon[X]++, plus current++ when you are in that dungeon (C z3/randomizer/newitems.asm:431-461).
- Combo `UpdateKeys` has a bug: `CMP.b $1F` (direct page) instead of `#$1F` (C z3/randomizer/pendantcrystalhud.asm:219). Don't assume the per-dungeon byte is up to date while inside.

**Scheme: absolute counts plus cause sets (never loses or duplicates)**

1. **Local value.** The client reads `eff(i)`:
   - `eff(i) = $7EF36F` when `$040C != $FF` and `$040C` maps to i;
   - otherwise `$7EF37C+i`;
   - in generic mode, `$7EF36F` inside any dungeon and `$7EF38B` outside.
   - `$7EF36F` alone is never diffed.
2. **Server state.** For each dungeon i the server keeps `K[i] = start[i] + |Got[i]| − |Spent[i]|`.
   - `Got[i]` is a set of key sources: location ids for chests and keysanity keys; room + bit (`k` $0400, `u` $0200) for drops and pots.
   - `Spent[i]` is a set of doors: room + door bit, `d`, $1000-$8000.
3. **Each tick.** `dk = eff(i) − base(i)`. The client attributes it to the room and location bits that became set in the same tick:
   - +1 per new key source;
   - −1 per new door bit. A door is unlocked in submodule 4 (V dungeon.c:5091), so at most one door opens per frame.
   - It sends `{i, ±1, cause}`. A leftover without a cause is sent as a plain delta and logged.
4. **On the server.** A new cause goes into its set, and the server broadcasts `K[i]`. A cause that is already in the set is a race (both opened the same chest or door). The sender then gets a compensation of −1 or +1. A negative result is held as debt and the byte is clamped to 0.
5. **Applying `K[i]`.**
   - Write `$7EF37C+i` (for i ∈ {0,1} write both `$7EF37C` and `$7EF37D`).
   - **If the player is in dungeon i, also write `$7EF36F`.** Otherwise SaveKeys would overwrite the per-dungeon byte on exit, or LoadKeys would ignore it on entry.
   - In generic mode, write `$7EF38B`, plus `$7EF36F` inside any dungeon.
   - Set `base(i) = K[i]`.
   - Absolute values make reconnects and crashes idempotent.
6. **Door bits travel with the room OR.** A door the partner opened is already open in your world when you load that room. For the room you are in, the hold rule in §1 applies, and a duplicate spend is refunded by step 4.
7. **HUD:** the key digits are drawn every frame from `$7EF36F` (Z newhud.asm:100-120).

## 3. Safe moment for writes

**`$10 ∈ {07,09} && $11 == 0` is confirmed. It is necessary but not enough.**

Evidence for the module test:

- The repo's shortcuts use exactly this gate (R core/ui/smz3_shortcuts.c:42).
- The combo ROM's own multiworld gate uses it too (C z3/multiworld.asm:138-147).
- A text box always switches to module `$0E` submodule 2 (V misc.c:944-951).
- The item menu is `$0E` sub 1, and the dungeon map `$0E` sub 3 (V dungeon.c:6596-6607). The overworld map is sub 7 (V overworld.c:752-765).
- Other `$0E` submodules: flute menu `$0A`, save menu `$0B`, potions 4/8/9, desert prayer 5 (V messaging.c:184-197).
- Dungeon submodule ≠0 means a transition, door unlock (4), shutters, stairs, swamp drain and so on (V dungeon.c:401-414). Overworld submodule ≠0 means a scroll or loading (V overworld.c:192-198).

Also block writes when any of these holds (from the combo gate, C z3/multiworld.asm:118-152):

- `$02E4 != 0`: Link immobilized. It is set during item receipt (V misc.c:719).
- `$03EF != 0`: sword held up.
- `$5D` not in {`$00` ground, `$04` swimming, `$11` dashing, `$17` permanent bunny}. This blocks `$15` hold-up-item (V player.c:1907), medallions 8/9/10, mirror `$14`, recoil, falling and so on.
- **Fewer than 10 consecutive frames** have passed the gate (`MULTIWORLD_DELAY`, C z3/multiworld.asm:145-152,171-173).
- Also block `$0112 != 0` (spell animation; it blocks the menu, V dungeon.c:6595).

Notes:

- **Modules that never pass the gate:** `$0B` is the special overworld (pedestal, Zora) and only waits (V misc.c:151-180). The same goes for 05/06/08/0A (loading), 0F/10 (spotlight), 11 (falling), 12 (game over), 13/16 (victory), 15, 17 (save and quit), 18, 19/1A (end).
- **Don't run the gate in NMI.** Writes go in between frames. The repo's hook runs in the main loop just before `Module_MainRouting` (Z framehook.asm:4-5), so a ROM-side gate in that hook is checked in the same frame it acts. Use it for anything the ROM has to call (§4).
- **The standalone `RxStatus` mailbox is not gated.** `PollService` also runs during text boxes (V messaging.c:291-293). Don't use it raw.

## 4. HUD and inventory refresh

| What | How it refreshes |
|---|---|
| Hearts, rupees, bombs, arrows, keys | Nothing to do. Redrawn every frame from the save bytes: `Hud_RefillLogic` is called each frame by Module07/09/0E (V dungeon.c:6553, overworld.c:725, messaging.c:293). The randomizer's `NewDrawHud` draws bombs, rupees, arrows and keys (Z newhud.asm:13-120) |
| Magic meter (½ magic), goal counter, dungeon prize and counters, item counter | Set `UpdateHUDFlag $7EBE00 = 1` (Z ram.asm:410; read at newhud.asm:68,125,150,200; cleared at :266). The combo's HUD has no such flag (C z3/randomizer/events.asm:9-15): call `HUD_RebuildLong $0DFA78`, as C z3/transition.asm:95-96 does |
| Y item box and `$0303` | Write `$0202 \|= $80`. The repo's hook then calls `HUD_RefreshIconLong $0DDB7F` (Z vanillalabels.asm:103) in module 07/09 (R core/z3gen/z3_rom.c:546-571, core/gen/smz3_rom.c:121-140). That runs `Hud_SearchForEquippedItem`, `Hud_UpdateHud` and `Hud_Rebuild` (V hud.c:243-248, 696-701). Needed when `$0202` was 0 (nothing equipped yet) or the equipped item's variant changed (bow→silver, bottle). Co-op seeds must install this hook |
| Item menu (Start) | Nothing to do. It is rebuilt from the bytes every time it opens (`Hud_Init`, V hud.c:503-509). Never write while `$10=$0E` |
| Sword, shield, armor and gloves look | Add a second request bit to the same hook (in a free WRAM byte outside the saved block). It calls `DecompSwordGfx $80D308`, `DecompShieldGfx $80D348`, `Palette_Sword $9BED03`, `Palette_Shield $9BED29` and `Palette_ArmorAndGloves $9BEDF9` (Z vanillalabels.asm:21-22,115-117). These are the calls the game makes on its own receipt (V misc.c:736-737, 787-798, called from bank 09, so they are long routines). Without it, palettes fix themselves on the next dungeon/OW load (V load_gfx.c:1725-1748), but the blade tiles stay wrong until a reload (V misc.c:555-556) |
| Alternative for items | Deliver them through `Link_ReceiveItem $87999D` from the gated hook. This gives the right progressive resolution, key routing (send a location's key `$24` as keysanity `$A0+i`), gfx, palettes, HUD and sound. Cost: method 0/3 shows the hold-up pose; method 2 does not (V player.c:1896-1909). The receiver's own counters (`TotalItemCounter`) also go up, so those bytes must be per player in that variant |

## 5. What is wrong in the draft (docs/PLAN_COOP.md §2)

1. **OW range.** `$7EF280-$7EF2FF` should be `$7EF280-$7EF33F`. Areas `$80-$BF` (pedestal `$7EF300`, Zora) are left out (Z sram.asm:55-69; V variables.h:1061-1062).
2. **"max per byte" for item bytes.** It is wrong for:
   - selection bytes that go down: `$340` (bow), `$341` (boomerang), `$344` (the witch sets 0), `$34C` (shovel/flute);
   - `$35A` (Pikit) and `$36B` (heart pieces wrap);
   - every progressive or counted item: sword, shield, mail, gloves, magic, `$36C`, `$370`, `$371`, `$390`, `$418`, `$423`. Concurrent pickups lose a level (§0.1).
3. **"Small key counts: current-dungeon count and per-dungeon counts".** `$7EF36F` must not be shared as a counter: it is an alias, and `$FF` outside (§2).
4. **Missing rows:** `$7EF379` (boots and flippers do nothing without it), `$7EF410-411`, `$7EF3C9`, `$7EF40F`, `$7EF414`, `$7EF416` bit 0, `$7EF417/422/46E`, `$7EF418`, `$7EF423`, `$7EF472`, `$7EF38E` (BowTracking; the draft names it, but it should drive `$340`), and `$7F64B8` (retro shops).
5. **"OR" on room and overworld data needs masks.** Mask out the water bits (they go down on purpose) and the quadrant bits. The current room's word is overwritten from the live copies on exit (V dungeon.c:8059-8064), so it has to be held back, not written.
6. **Side effects.** The draft says gear graphics and palette reload "only on its own item get". Palettes also reload on every dungeon/OW load; only the sword and shield **tiles** need a call (§4). The partner's chest in your room also gives its item **again** if you open it, not just "stays drawn closed" (V dungeon.c:5704-5790).
7. **Safe moment.** Confirmed, but it needs `$02E4`, `$03EF`, the `$5D` whitelist and a 10-frame settle (C z3/multiworld.asm:118-152). Also, in the combo, it must check which game is running (SM → write the SRAM image).
8. **Rupees row.** Correct. Add: `$7EF362` (the shown count) is never written.

## 6. Chests, doors, items and events opened live (ALttP alone)

The current room's word still waits (§1), but its chests and doors no longer have to. The other way round, the room the player
stands in goes out before the player leaves it: at module `$07` submodule 0 the host's scan reads its live copies
(`$0402` >> 4 and `$0400` & `$F000`) with the save word, so a partner in that room or the next sees the door or chest
open at once. `tools/coop/live_open.asm`
(assembled with the puppet into `core/z3gen/z3_puppet_data.c`, called by `PuppetFrame` after the game's frame) does what
the game's own routines do, one change a frame, only at module `$07` submodule 0:

- Mailbox, written by `smz3_coop.c` at the safe moment while the player is in a dungeon or house: `$7F7780` the room,
  `$7F7782` its shared chest bits as `$0402` has them (save bits 4-9 << 4: chests and big key locks by index),
  `$7F7784` its shared door bits as `$0400` has them (`$F000`), `$7F7786` = 1 when a neighbour room got door bits.
- A chest: the opened tiles from the game's tile data (small `$9B52+$14A4`, big `$9B52+$14C4`, big key lock the floor at
  `$046A`) into the tilemap `$7E2000` and the NMI's upload list `$1000` (VRAM address as `Dungeon_MapVramAddr`),
  attributes `$27` (none for a lock), `$0402` |= its bit, the room's word saved as `Dung_SaveDataForCurrentRoom` does.
  A big chest is told from a small one by its attribute three rows down. No item, no big key needed.
- A door: one of the room's doors whose slot (or slot + 8) has the bit, of a type a key, the big key or a bomb opens
  (`$1C`-`$2E` but `$2C`), still closed (attribute `$F0`+slot at its tilemap address / 2 + 65): `$068E` = that
  position and `JSL $81D467` (OpenCrackedDoor: `Dungeon_OpeningLockedDoor_Combined(skip_anim)`), which draws it open,
  sets `$0400`/`$068C` and the attributes; then the room's word. No key is spent: the shared count already has it.
  Only when `$18` is 0 (the overlay upload is free this frame).
- A curtain (`$32`, still closed by the same attribute test): `X` = its attribute position, `$0C` = 0 and
  `JSL $81D18A`, the sword slash's own path past its sword test (bits in `$0400`/`$068C`, the cut tiles, attributes and
  the overlay upload; it ends in RTL).
- A big blast wall (`$30`): blown up by the room's own tag routine, as its switch would (`Dung_TagRoutine_BlastWallStuff`
  past the switch test, `$01:C68A`, `$0E` = the tag, ends in RTS), when the room's tag 20 (floor switch) or 28 (pull
  switch) is still set, which means it has not gone off here, and `$0454` is 0 (no wall blowing up). The explosion
  plays and Link waits through it, as with the switch; the game sets the door's bit and the quadrant flags at the end.
- A door bit the ROM has no way to open (a closed door of another kind: shutters and the like, which the room's own
  trigger drives on each visit) goes to `$7F7788` (ORed; not when the door shows open from the other side). The host
  reads and clears it, and shows the notice below.
- A door opened from the other side: when a neighbour's word gets door bits the ROM runs the room load's check again
  (`Dungeon_CheckAdjacentRoomsForOpenDoors`, `$01:B759`, for the four neighbours, with `$19A0` holding the room's
  door list from the room data as during the load), keeps and puts back everything it writes (`$068C`, `$0468`,
  `$B7`-`$B9`, `$1100`-`$112F`, `$19A0`-`$19BF`), and opens the doors it would have opened. The bank `$01` routines end
  in RTS: they are called with the return pushed to the RTL at `$81:D50D`.
- The give: a partner's item from a location of the room the player stands in no longer waits. The host writes
  `$7F7742` (the location's `$0402` bit) and `$7F7744` (the room) with the request; `GiveMark` (called by the give hook
  before the game's frame) gives nothing if `$0402` already has the bit (the player took it first, in an earlier frame).
  Else, for a chest (an index under `$0498`), it gives and puts the bit in `$7F7746`, which `LiveOpen` opens in the same
  frame, under the held-up item; the host leaves that chest out of `$7F7782` until the give is taken. For any other
  location of the room (`$0402` bits `$2000`/`$4000`: heart pieces and items standing on the floor, an item under a
  torch, an NPC's gift) it sets the bit in `$0402` and the save, and takes away a sprite of it lying there, as its pickup
  does (`$0DD0` = 0): an `EB` heart piece or `EA` heart container (bit `$2000` if its x high byte `$0D30` is odd, else
  `$4000`, as `HeartUpgrade_SetObtainedFlag`), or a `3B` item under a torch indoors (`$4000` for the room's first,
  `$2000` for its second, `kDashItemMask[$0CBA]`). A later spawn sees the bit and does not appear. A boss's heart
  container (`$8000`) goes this way only while it lies there (`EA` with `$0D90` set): that bit before it would end the
  fight (it starts the prize), so until then it waits for the player to leave, as before.
- An overworld area's item (`$7EF280`+area bit 6: Spectacle Rock, the floating island, Zora's ledge, the lake island,
  the desert ledge, the maze race, the digging game) goes the same way: `$7F7744` = `$8000`+area, `$7F7742` the bit.
  `GiveMark` gives nothing if the area byte has it, else sets it and, when the player stands in that area, takes away
  any `EB`/`EA` sprite there (one item per area). The item `$FF` gives nothing and only marks: the host sends it for a
  location whose item is rupees the finder's counter already shares, so its sprite goes too.
  While the request waits for Link to be free (swimming, knocked back, paused), the host does not write that area bit
  itself, or `GiveMark` would find it set and give nothing.
- Overworld (module `$09`, submodule 0): a bombed entrance (`$7EF280`+area bit 1) whose map16 tiles are not there yet
  is drawn as the area load does (`$0DB4`/`$0DB5` at `kSecondaryOverlayPerOw[area]`, `$02:EB29`; tiles from `$0F:8000`
  as `Overworld_AlterTileHardcore`).
- An area event (`$7EF280`+area bit 5: the castle gate and Agahnim's barrier, Turtle Rock, Misery Mire, the pyramid
  hole, the weathervane and the like) is drawn at once, in three steps with the host (`$7F778A`, the area in
  `$7F778B`): when the host writes the partner's bit 5 for the area the player stands in, it keeps a copy of the map16
  tilemap (`$7E2000`, 8 KB) and writes 1; the ROM runs the area load's `Overworld_LoadEventOverlay` (`JSL $87FAE2`,
  X = area) and writes 2; the host lists the cells that changed and are on screen or within 32 pixels of it at
  `$7F7800` (byte positions, count `$7F778C`) and writes 3; the ROM draws them a few a frame (`$7F778E` the next) with
  the bombed entrance's routine and writes 0. The cells off screen are already in the tilemap and come in as the
  screen scrolls (the VRAM tilemap wraps at 512 pixels, so drawing them would overwrite what is shown). Collision
  follows the map16 tilemap. The dam's bit 5 is not shared at all (§1).
- A notice where nothing can be drawn: while the player stands in a room, the partner's bits for it that no live path
  shows (the room's events: save bits 4-11 past its chests that are no location's own, such as water, moving walls,
  torches or a bombed floor; and the door bits from `$7F7788`) show "Opened by a partner: re-enter if you don't see
  it" through `notice`/`notice_seq` (PC, 3DS and Android), once per bit while the player stays in that room.
  In the overworld the same notice shows for an area bit no live path draws, while the player is in that area: bits
  other than the event (5), the bombed entrance (1) and the area's own location bit, such as the randomizer's
  Agahnim barrier (area `$1B` bit 6; bit 5 there is the castle gate, already set in open mode).
