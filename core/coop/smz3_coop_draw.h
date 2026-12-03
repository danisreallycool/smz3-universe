/* The co-op partners drawn by the host over the game's picture (docs/PLAN_COOP_OVERLAY.md §2), for every frontend.
 * Each partner is rebuilt from the OAM entries their game drew for Link (smz3_coop_pose.h), with the tiles taken from
 * their own Link block (the sprite their run was built with), their mail, gloves, sword and shield, and their tunic
 * colour, plus their name over the head. smz_draw_partners hands out the pieces, back to front, already decoded to
 * colours; PC, web and Android blit them into the picture, the 3DS draws them as quads. */
#ifndef SMZ3_COOP_DRAW_H
#define SMZ3_COOP_DRAW_H

#include <stddef.h>
#include <stdint.h>
#include "smz3_coop.h"
#include "smz3_coop_pose.h"

#define SMZ_LINK_BLOCK (0x7000 + 120 + 4)   /* Link's sheet, 4 palettes (green, blue, red mail, bunny), 2 glove colours */
#define SMZ_LINK_B64 ((SMZ_LINK_BLOCK + 2) / 3 * 4)
#define SMZ_PIECES 96

enum { SMZ_PIECE_UNDER_LINK = 1, SMZ_PIECE_LABEL = 2 };

/* A piece: w x h pixels (at most 16 x 16) at x, y on the SNES screen, 0xAARRGGBB with alpha 0 for none, the OBJ
 * priority it was drawn with (0-3), and flags: SMZ_PIECE_UNDER_LINK when it goes behind the local Link's pixels,
 * SMZ_PIECE_LABEL for a name, which goes over everything. */
typedef struct {
    int16_t x, y;
    uint8_t w, h, prio, flags;
    uint32_t px[16 * 16];
} SmzPiece;

typedef struct {
    uint8_t block[4][SMZ_LINK_BLOCK];        /* each seat's Link block */
    char block_of[4][20];                    /* the sprite hash each block is for ("" for none yet) */
    uint8_t gear[4][0x480];                  /* each seat's sword and shield tiles, as the game lays them at $7E9000 */
    int gear_for[4];                         /* the sword * 16 + shield they were made for, -1 for none */
    int cam[2][3];                           /* the camera ($E2, $E8) and the local Link's y of the last two frames */
    int have_cam;
    int tunic_was;                           /* the tunic smz_tunic_wram last put on the local Link */
} SmzDraw;

/* The tunic colours a player can pick (index 0: the sprite's own), as the room's tunic value (0 or 0x8000 | BGR555). */
#define SMZ_TUNICS 16
extern const char *const SMZ_TUNIC_NAMES[SMZ_TUNICS];
int smz_tunic_value(int index);
/* The name of a room tunic value, NULL for the sprite's own or one not in the list. */
const char *smz_tunic_name(int value);

void smz_draw_reset(SmzDraw *d);
/* After every frame of A Link to the Past: the local Link in his tunic colour (0: the sprite's own), in the game's own
 * palette buffers, so the player sees himself as the partners do. Leaves them while the game fades or flashes them. */
void smz_tunic_wram(SmzDraw *d, uint8_t *wram, size_t len, const uint8_t *rom, size_t rom_len, int tunic);
/* After every frame: keeps that frame's camera, so the drawing can use the one its picture shows. */
void smz_draw_frame_end(SmzDraw *d, const uint8_t *wram, size_t wram_len);
/* The pieces for the partners near this player (smz_pose_near), with the camera of `back` frames ago (0: the frame just
 * run, 1: the one before). vram is the sprite VRAM (64 KB), cgram the 256 colours (BGR555); rom the running ROM.
 * show_names 0 hides every name. Returns how many pieces it wrote (at most max). */
int smz_draw_partners(SmzDraw *d, const SmzCoop *c, const SmzPoses *ps, const uint8_t *wram, size_t wram_len,
                      const uint8_t *vram, const uint16_t *cgram, const uint8_t *rom, size_t rom_len, int back,
                      int show_names, uint32_t now_ms, SmzPiece *out, int max);
/* A seat's Link block came (base64, from GET /api/coop/sprite): keeps it for that hash. Returns 1 when it was good. */
int smz_draw_take_block(SmzDraw *d, int seat, const char *hash, const char *b64);
/* The seats whose block is missing or out of date (bit per seat), for the host to fetch. */
int smz_draw_wanted(const SmzDraw *d, const SmzCoop *c);
/* This player's Link block from the running ALttP ROM, in base64 (SMZ_LINK_B64 + 1 bytes of room). Returns its length. */
int smz_draw_my_block_b64(const uint8_t *rom, size_t rom_len, char *out, size_t cap);

#endif
