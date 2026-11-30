/* Building the playable ROM: the two game ROMs combined, the IPS patches, the seed's patches and the checksum. */
#ifndef SMZ3_ROM_H
#define SMZ3_ROM_H

#include <stddef.h>
#include <stdint.h>
#include "smz3_patch.h"

#define SMZ_SM_SIZE 0x300000
#define SMZ_Z3_SIZE 0x100000

/* Super Metroid (3 MB, no header) and A Link to the Past (1 MB, no header) into the 6 MB layout. */
void smz_rom_combine(uint8_t *out, const uint8_t *sm, const uint8_t *z3);

/* IPS patch addressed in the combined layout (the base randomizer patch). */
int smz_ips_apply(uint8_t *rom, const uint8_t *ips, size_t len);
/* IPS patch written for the original Super Metroid ROM (the Cas' patches). */
int smz_ips_apply_sm(uint8_t *rom, const uint8_t *ips, size_t len);

void smz_rom_checksum(uint8_t *rom);
/* Super Metroid's default button bindings set to shot Y, jump B, dash A and item cancel X at the four places its code loads
 * them, in the combined ROM (combined 1) or in a standalone Super Metroid LoROM (combined 0). A site that does not hold the
 * expected code is left as it is; a save keeps the bindings the player set in it. */
void smz_rom_sm_default_controls(uint8_t *rom, int combined);
/* Hooks the item shortcuts use (core/ui/smz3_shortcuts.h): once a frame each game checks a request bit the host sets and
 * calls its own refresh routine (SM beam tiles and palette, ALttP Y item icon). 0 when written, -1 when the ROM is not the
 * expected one (then it is left as it was). */
int smz_rom_shortcut_hooks(uint8_t *rom);
/* Co-op (docs/coop/S4_SM_SHARING.md §1.2): the seats' names in rows 1-4 of the multiworld player table, which the combo's
 * receive queue shows as the item's finder ("Player n" for an empty name). The caller fixes the checksum. */
void smz_rom_coop_names(uint8_t *rom, const char *const names[4]);
/* A new game that starts elsewhere (Draft races). Super Metroid: at the save station `station` of `area` (0 Crateria,
 * 1 Brinstar, 2 Norfair, 3 Wrecked Ship, 4 Maridia, 5 Tourian). ALttP: through entry `exit` of the combined ROM's
 * teleport table (0 to 3, the exits of the portals from Super Metroid). 0 when written, -1 when the ROM is not the
 * expected one. Both use $85:FF80-FFAF, after the shortcut hooks. */
int smz_rom_start_sm(uint8_t *rom, int area, int station);
int smz_rom_start_z3(uint8_t *rom, int exit);

/* File names of the IPS patches to apply after the seed's patches with the tracker's default options, in order. */
extern const char *const SMZ_DEFAULT_CAS_IPS[];
extern const int SMZ_DEFAULT_CAS_IPS_COUNT;

#endif
