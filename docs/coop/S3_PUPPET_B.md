# S3: puppet B (second Link drawn by a ROM hook), research

Paths: `Z3` = the zelda3 C reference (snesrev/zelda3 on GitHub, `src/`), `ZR` = `vendor/z3randomizer` (standalone ALttP
base, the commit `tools/z3/build_z3_ips.sh` pins), `CB` = `vendor/SMZ3Randomizer/alttp_sm_combo_randomizer_rom`.
ROM addresses were checked against `rom/alttp_jp_v1.sfc`. Research only: nothing was assembled or run.

## Verdict

Go for B with 1 puppet. With 2 or 3 puppets B runs out of sprite VRAM, and partners can't reliably get colours of
their own. The partner's whole body pose comes for free: the sender sends its own already-resolved frame
index, so the receiver doesn't need to rebuild Link's state machine. Two things don't fit:

- VRAM: no sprite VRAM tile is free all the time. 3 to 4 16x16 cells are free under conditions (no follower, not
  flying), which is enough for 1 puppet with a sword or 2 without one.
- Palettes: no 16-colour OBJ palette is free. Each puppet uses Link's palette 7, so it shows the local player's skin
  and colours.

Proposal: B for the nearest partner, plus a fallback (A overlay, or frames shared between puppets) for the other two.
Distinct colours become an option that applies only in rooms where it works.

## 1. How Link is drawn

State bytes (Z3 `variables.h`):

| Address | Meaning |
|---|---|
| `$20/$22/$24` | y, x, z (`:19-21`) |
| `$2E` | animation step (`:30`) |
| `$2F` | facing, 0/2/4/6 (`:31`) |
| `$3A` | B/Y held (`:38`) |
| `$3C` | sword frame `button_b_frames` (`:40`) |
| `$4B` | visibility (`:54`) |
| `$5D` | handler state (`:69`) |
| `$0300/$0301/$0308/$031C` | item timer, item in hand, state bits, spin (`:266-288`) |
| `$EE` | lower level (`:141`) |
| `$E2/$E8` | camera, `BG2HOFS/VOFS_copy2` (`:135,138`) |

Pose resolution: `LinkOam_Main` (`$0D:A18E`, Z3 `player_oam.c:761-1132`) reduces all of that state to:

- `yt` (action row), stored at `$0354` (`:900`, `variables.h:319`).
- `rt` (frame within the row), stored at `$0076` (`:904`).
- `r2 = kPlayerOamOtherOffs[dir*40+yt] + rt` (`:908`). The table is at ROM `$0D:9EF0`.
- `r4loc = kPlayerOamSpriteLocs[r2]` (`$0D:9CF1`).
- Body frame `j = kLinkDmaGraphicsIndices[r2]` (`$0D:85FB`, words), stored as `$0100 = j*2` (`:1072-1073`).

OAM pieces: the body is two 16x16 sprites (`:1075-1095`):

- Head: char `$00` at `(x + body[j].x, y + body[j].y - z)`.
- Torso: char `$02` at `(x, y - z + 8)`.
- `kLinkSpriteBodys[j]` is 3 bytes each `{y, x, tile}` at ROM `$0D:8000`. The high nibble of `tile` is the head's
  flip and priority bits, the low nibble the torso's, and `$F` means the piece isn't drawn.
- Shadow: two 8x8 sprites at char `$6C` (`:1050-1062`, table `:719`). They're static tiles in the misc sheet.
- Sword (`:977-1008`): 3 pieces from `kSwordTiledata`, via `kPlayerOam_Main_SwordStuff_array1[r2]`.
- Shield (`:1011-1033`) and held items (`spr1/spr2`, `:912-946`): further pieces.
- Up to 12 OAM entries in total, at `sort_sprites_offset` = `$0190` (entry 100), or `$00E0` in rooms with two
  layers (`:13,777`).

Tiles are uploaded by DMA every frame:

- `NMI_PrepareSprites` (`$00:85FC`) sets the sources (Z3 `misc.c:399-402`):
  - `src_head = kLinkDmaSources1[j]` (ROM `$00:9396`)
  - `src_torso = kLinkDmaSources2[j]` (ROM `$00:95F4`)
  - each one `+$200` for its bottom row.
- `NMI_DoUpdates` (`$00:89E0`) copies 2 x `$40` bytes per 16x16 cell to VRAM `$4000/$4100` (head) and `$4020/$4120`
  (torso), plus sword and shield cells `$4050-$40C0`/`$4150-$41C0` (Z3 `nmi.c:172-204`).
- The bank is read from `$7E00BC` (`PlayerSpriteBank`) in both bases: ZR `spriteswap.asm:1-2` and
  `init.asm:54` (`#$10`), CB `z3/randomizer/spriteswap.asm:1-2`. So the hook can DMA from the same graphics with
  `LDA $BC`.

Palette: Link uses OBJ palette 7: `link_palette_bits_of_oam = $0E00` (`player_oam.c:908`). It switches to
palette 0 when `palette_swap_flag $0ABD` is set.

The sprite palette map is in Z3 `load_gfx.c:1970-1997`:

| Palette | Contents |
|---|---|
| 0 | aux and misc |
| 1-4 | common sprites |
| 5 | aux (left half), sword and shield (right half) |
| 6 | aux (left half), misc environment (right half) |
| 7 | Link's armour and gloves |

Sprite VRAM is `$4000-$5FFF` (512 tiles, Z3 `load_gfx.c`):

| VRAM | Tiles | Contents | Source |
|---|---|---|---|
| `$4000-$43FF` | `$00-$3F` | default sheet 0; rows 0-3 partly re-DMA'd every frame | `:849-860` |
| `$4400` | `$40-$7F` | misc sheet | `:980` |
| `$4800/$4C00` | `$80-$FF` | common sheets 6/7 | `:982-983` |
| `$5000-$5FFF` | `$100-$1FF` | 4 enemy subsets, per room | `:823-826` |

## 2. Hook design

Frame hook. Main loop: `$00:8053 JSR ClearOam`, `$00:8056 JSL Module_MainRouting`, `$00:805A JSR $85FC`
(NMI_PrepareSprites); bytes checked in the ROM.

- Both bases already turn `$8056` into `JSL FrameHookAction` (ZR `hooks.asm:17-18`, CB `z3/randomizer/hooks.asm:12-13`).
  `FrameHookAction` calls Module_MainRouting first (ZR `framehook.asm:4-5`).
- **Puppet frame hook:** retarget that JSL to `PuppetFrame`, which does `JSL <original operand>` and then draws.
  `core/gen` reads the original operand from the ROM when it applies the patch, so one patch works on both bases.
- At that point Link's and the sprites' OAM for this frame exist, and `NMI_PrepareSprites` hasn't yet packed the
  extended-OAM bytes (`$0A20`, `misc.c:392-397`) or set the DMA sources. It covers the dungeon (module `$07`) and the
  overworld (`$09/$0B`) the same way.

NMI hook: `$00:8B62` holds `A9 01 8D 0B 42` (LDA #$01 : STA $420B). That's the last DMA trigger of the core
block (animated tiles, `nmi.c:204`), and it runs only when `$0710 == 0`.

- Replace it with `JSL PuppetNMI : NOP`. PuppetNMI replays those two instructions, then DMAs the puppet's cells.
- Running after the vanilla follower DMA (`nmi.c:192-197`) is required, because the puppet overwrites those cells.
- Neither base patches `$89E0-$8B66`; the only nearby org is ZR `hooks.asm:2439` at `$8BE5`.

Gate, checked inside PuppetFrame:

- `$10 ∈ {07, 09, 0B}`
- `$11 == 0` (it could later allow `0E` for text boxes)
- `$0710 == 0`
- the block's active flag is set

Everything else stays off: menus and the Mode 7 map (`0E`), spotlight, falling, death, attract, mirror warp,
victory, Ganon, triforce room, credits (module list in `misc.c:151-179`).

OAM: use the game's allocator, the way sprites near Link do (`Oam_AllocateDeferToPlayer`, `sprite.c:2920-2934`):

- Region C (`$00-$30`, drawn in front of Link) when the partner is below Link.
- Region B (`$1D0-$200`, drawn behind) otherwise.
- The routines are `Oam_AllocateFromRegionB/C` (`$0D:BA84`/`$0D:BA88`, `sprite.c:4031-4066`). On overflow they reuse a
  rotating slot, which gives the same flicker vanilla enemies have.
- Per puppet: 2 entries for the body and 2 for the shadow (+3 for the sword). 3 puppets take 12 to 21 entries.
- Don't use Link's fixed slots `$0190-$01BF`. The gaps `$170` and `$1C0` belong to the follower (`tagalong.c:133-134`).

Priority: bits 12-13 come from the partner's `$EE` through the vanilla table `{$2000,$1000}` (`player_oam.c:12`),
so a partner on the lower layer goes behind bridges and walls like Link does.

VRAM is the hard limit. There is no free 16x16 cell. These are free only under conditions:

| Cell (head/torso/sword) | VRAM | Free when | Vanilla user |
|---|---|---|---|
| chars `$20`,`$22`,`$24` | `$4200/$4300`, `$4220/$4320`, `$4240/$4340` | `$7EF3CC == 0` (no follower) | follower DMA (`nmi.c:192-197`, `misc.c:444-447`) |
| char `$0E` | `$40E0/$41E0` | `$0AF4 == 0` (not flying) | bird (`nmi.c:199-202`); what sheet 0 keeps there must be checked |
| enemy-subset tiles | e.g. `$5C60`, `$5A40` | per room only | the randomizer itself uses free tiles in shop rooms (ZR `shopkeeper.asm:1-3`) |

- So: puppet 1 goes in the follower cells. A 2nd body-only puppet might fit in the bird cell plus one more verified
  cell.
- With a follower present (Zelda, old man, the bomb), the puppet has no cells: fall back to A, or take turns.
- DMA budget: one body cell is 4 x `$40` = `$100` bytes, `$180` with the sword. 3 puppets add about `$480` bytes
  to a vanilla vblank that already moves about `$900-$C00` (Link, items, `$400` animated tiles, `$220` OAM), within a
  vblank of about 6 KB. Skip puppet DMA on frames that also upload CGRAM or BG data.

Palettes: there is no free full palette (table above), so 3 extra Link palettes can't be loaded. Options:

- **(a)** Reuse palette 7. Always safe, but the puppet looks exactly like the local Link.
- **(b)** Borrow palette 0 or 6 for one partner. Each frame, scan the active sprites' palette bits (`$0F50,X`, bits 1-3)
  plus the ancillae, and upload 30 bytes to CGRAM with our own DMA only while nobody uses it. That gives at most 1-2
  distinct colours, depending on the room, and the colour flips back when an enemy that uses that palette appears.
- **(c)** A marker sprite above the head (needs one more 8x8 tile). Partners can then be told apart without any
  palette.

## 3. Poses

The cheap way is to send what the sender has already resolved. The sender reads its own `$0100/2` (`j`, 0-302) and `r2`
(rebuilt from `$2F`, `$0354` and `$0076` with the `$0D:9EF0` table). With them the receiver draws:

- every body pose, through `kLinkSpriteBodys[j]` and `kLinkDmaSources1/2[j]`: standing, walking in 4 directions, the
  body of a sword swing and of a spin, item use, swimming, falling, lifting, dashing, the bunny form
- the shadow from `$2F`

So the hook needs no state machine. This replaces the plan's idea of mapping pose ids to frames.

The S1 message should carry: x, y (16-bit each), z, facing, `j` (9 bits), `r2` (9 bits), `$EE`, the visibility and
blink bit, and a flag for "same room or area". That's about 12 bytes.

More work:

| Piece | Cost | Why |
|---|---|---|
| Sword blade | about 1 day | 1 more cell; DMA from the local player's decompressed sword graphics in WRAM (`kLinkDmaSources4[link_dma_var3]`, `misc.c:405-406`); remap the `kSwordTiledata` chars (`$05/$06/$15/$16`) to the puppet's cell |
| Shield, held items, rods, sparkles, grass and water ripples | skip in v1 | each needs more cells |
| Animation rate | message option | `j` changes every 2-4 frames, so at 12 Hz walking looks stepped; the message could carry 2 samples |

## 4. Free WRAM and ROM

WRAM: use `PrivateBlockWRAM = $7F7700`, `$500` bytes "reserved for 3rd party use", which is in both bases:

- ZR `ram.asm:611`, CB `z3/randomizer/ram.asm:555`.
- Neither base nor this repo's code references it.
- Layout: `$7F7700` header (enable, palette mode, chosen cells), then `$7F7710 + 16*n` for partners n = 0-2.
- The frontends write it at WRAM offset `0x17700`.
- In SMZ3, while Super Metroid runs, `$7F` holds SM level data. The client must write the block only when
  `core/smz3_state.c` says ALttP is the live game.

ROM, standalone ALttP (LoROM, 2 MB):

- `patches/z3_base.ips` leaves banks `$A5-$A8`, `$AA-$AE` and `$B4-$BE` blank (checked by parsing the IPS).
- The Enemizer's base patch writes `$A6`, `$A9` and `$B6` (parsed from `core/z3gen/z3_enemizer_gen.c`).
- `core/z3gen` writes `$AF`, `$B0` and `$BF`.
- **Use `$B8:8000`** (PC `0x1C0000`). The hook is under 1 KB.

ROM, SMZ3 (ExHiROM):

- `CB/banks.txt` lists `43:0000-7FFF`, `4C-4F`, `5B-5D` and `F9-FC` as free space.
- All of them are blank in `rom/smz3_test_popoie_fang.sfc`. **Use `$F9:0000`.**

Delivery: a small asar source assembled twice: `$80`-bank addresses for ZR, `$00`-bank for CB, each with its own
free-bank org. That gives two tiny IPS files that `core/gen` applies after the base, only for co-op room seeds, so race
and normal ROMs are unchanged. `core/gen` should check that the target range is blank before it writes.

## 5. Costs and risks

CPU per frame: the 65816 work is about 400 cycles per puppet in the frame hook and about 80 in the NMI. 3 puppets
add 1-2 % of a frame. ALttP already lags in a few busy rooms, and that could get slightly worse there.

On the Old 3DS the host cost is close to zero:

- snes9x runs a fixed number of cycles per frame, because ALttP waits for NMI in an idle loop.
- The extra cost is 8-12 tiles re-decoded per puppet per frame in snes9x_3ds's tile cache; Link already does about 30.
- Compare A: one quad per puppet.

Puppets can flicker:

- in crowded rooms (regions B/C overflow)
- when more than 32 sprites (34 tiles) share a scanline
- when puppets have to take turns on shared cells

The hook must stay off in: Mode 7 map and menus (`0E`), screen transitions (`$11 != 0`), `$0710 != 0`, the modules listed in
§2, SM in SMZ3, and a follower present when its cells are in use.

Unknown until the prototype: whether the bird cell `$0E` and other sheet-0 tiles are really unused, which needs a
VRAM viewer in a few rooms. Also how strictly snes9x and snes9x_3ds enforce the vblank DMA limit.

Estimate:

| Step | Time |
|---|---|
| 1 puppet, body + shadow + layering, ZR | 2-3 days |
| + sword | +1 day |
| + SMZ3 build and gating | +1 day |
| 2nd and 3rd puppet (cell allocation, sharing or A fallback) | +2-3 days, still with the VRAM risk |
| Distinct colours (option b) | +1 day, room-dependent |

First prototype step. Do this only with the owner's OK, since it means running a build in an emulator.

1. Assemble `PuppetFrame` + `PuppetNMI` for ZR only.
2. Draw a static standing-down Link (`j = 0`), with its shadow, at the `$7F7710` position.
3. Have the PC frontend write Link's own position + 32 px every frame.
4. Check on the overworld and in one dungeon, with no follower, that the puppet tiles show in chars `$20/$22` and that
   the puppet goes behind or in front of Link as y changes.
5. Next, feed `j` and position recorded from a real run.

## Sword and shield (design, 2026-11-30)

How the game draws them (snesrev/zelda3 `player_oam.c` `LinkOam_Main`, `misc.c` before `NMI_DoUpdates`, `nmi.c`):

- Link's sprites go into a fixed run of the OAM buffer that starts at `sort_sprites_offset_into_oam_buffer` (`0xE0` or
  `0x190`): body (2), sword (up to 3 entries of 8x8), shield (up to 3), shadow (2). The sword and shield are drawn only
  when the player has them and the pose calls for them (`PlayerOam_WantInvokeSword`, `link_shield_type`), so copying
  what the partner's game drew gives "only if they have it" for free, including no sword while an item is in hand.
- Their tiles are not fixed: every NMI the game uploads the frame's sword tiles from work RAM to VRAM `$4050`/`$4150`
  (chars `$05-$06`, `$15-$16`; source `dma_source_addr_6`, `+$180` for the bottom row) and the shield's to
  `$4070`/`$4170` (chars `$07-$08`, `$17-$18`; source `dma_source_addr_7`, `+$C0`). The sources are work RAM addresses
  picked from `link_dma_var3`/`var4`. Equipment levels are shared in co-op, so the partner's source address points at the
  same tiles in our own work RAM.

Plan:

1. Sender: next to the body pose, the two source addresses and the sword/shield OAM entries of Link's run that use chars
   `$05-$08`/`$15-$18`, each as x/y relative to Link's screen position, char, attributes and the size bit (at most 6,
   so the message stays under the relay's 64 bytes).
2. Puppet NMI: when there are entries, upload the partner's sword and shield rows from those work RAM addresses into
   free cells next to the body, and the frame hook draws the entries at the puppet's position with the chars moved to
   those cells. The cells: the follower area `$4200-$43FF` gives chars `$24-$27`/`$34-$37` after the body (`$20-$23`/
   `$30-$33`); that is 8 for 8 tiles plus the marker, one short, so either the marker moves to a char that is checked
   free first, or the shield's bottom row is shared with the sword's when both show (they rarely use all 4 tiles each).
   To check in the VRAM viewer before writing it: what else uses chars `$28-$2F`/`$38-$3F`.
3. Gated as the body is: no puppet tiles while a follower has the cells.

As built (e7eafc7, 5df3956), tested with two PC clients on staging:

- Cells: chars `$26-$2F`/`$36-$3F` are not free (the default follower sheet fills them), so the sword goes to
  `$24-$25`/`$34-$35` and the marker gives way while the sword shows; the shield goes to the pushed block's
  `$0C-$0D`/`$1C-$1D`.
- Order: each entry in the pose message has bit 7 of its size byte set when a body entry came before it in Link's run.
  The puppet puts the entries without it (the shield facing down) before its head and torso in OAM, and the rest after
  the marker.
- Seen working: the sword drawn and held, the shield in all four directions, nothing drawn without them.
- Not drawn yet: the shadow, and the frames that use the item-in-hand cells (`$09-$0A`/`$19-$1A`).
