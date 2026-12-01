/* ALttP cave interiors on the tracker map. The game has no map of its caves, but while Link is in one the whole room is in
 * memory: both 64 x 64 tile layers in work RAM ($7E2000 BG2, $7E4000 BG1), the palette ($7EC500) and the tiles in video
 * RAM (BG char base $4000). smz_cave_capture draws the room from them and keeps the last rooms seen, so a cave of several
 * rooms shows the ones already walked through, each with every part Link can walk to (the room's collision map, $7F2000). */
#ifndef SMZ3_CAVE_H
#define SMZ3_CAVE_H

#include <stddef.h>
#include <stdint.h>

#define SMZ_CAVE_PX 512        /* a room is 512 x 512 pixels */
#define SMZ_CAVE_SLOTS 6

typedef struct {
    int room;                  /* the underworld room ($A0), -1 when the slot is free */
    uint32_t used, sum;        /* last capture (smz_cave_capture's clock) and the checksum of what it was drawn from */
    uint32_t visit;            /* the stay in caves it was seen in: rooms of one stay are shown together */
    int quads;                 /* bit per 256 px quadrant (0 top left, 1 top right, 2, 3 below): seen on screen or walkable to */
    int x0, y0, x1, y1;        /* their box in the room's pixels */
    uint8_t pix[SMZ_CAVE_PX * SMZ_CAVE_PX];   /* palette index, 0 = nothing */
    uint32_t pal[256];         /* 0xAARRGGBB */
} SmzCaveRoom;

typedef struct {
    SmzCaveRoom r[SMZ_CAVE_SLOTS];
    uint32_t clock, visit;
    int seq;                   /* grows when any picture changes */
} SmzCave;

void smz_cave_init(SmzCave *c);
/* Link's room and his spot in it (0..511) when he stands in a cave (indoors, no dungeon, normal play); else -1. */
int smz_cave_here(const uint8_t *wram, size_t wram_len, int *lx, int *ly);
/* The same while the cave stays on screen: normal play, room changes, and the item menu or a text box over it. */
int smz_cave_shown(const uint8_t *wram, size_t wram_len, int *lx, int *ly);
/* Draws Link's cave room from the work RAM and the video RAM (64 KB, as libretro and snes9x keep it). Returns the slot, -1
 * when he is not in a cave. Cheap when nothing changed (the checksum is compared first). */
int smz_cave_capture(SmzCave *c, const uint8_t *wram, size_t wram_len, const uint8_t *vram, size_t vram_len);
/* The rooms to show with room: it and the rooms kept that touch it on the room grid, through each other, when they were
 * seen in the same stay. Writes their slots to out and the group's box in pixels of the 16-column room grid; returns how
 * many (0 if room is not kept). */
int smz_cave_group(const SmzCave *c, int room, int out[SMZ_CAVE_SLOTS], int *x0, int *y0, int *x1, int *y1);
/* A kept room's picture as 0xAARRGGBB pixels, SMZ_CAVE_PX wide; quadrants never on screen are 0 (see-through). */
void smz_cave_argb(const SmzCaveRoom *r, uint32_t *out);
/* A partner's place in the cave from smz_coop_where's five values: the room and the spot, -1 when not indoors in a cave. */
int smz_cave_where(const int where[5], int *lx, int *ly);

#endif
