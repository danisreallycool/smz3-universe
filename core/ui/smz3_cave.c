#include "smz3_cave.h"

#include <string.h>

#define BG2_MAP 0x2000
#define BG1_MAP 0x4000
#define PALETTE 0xC500
#define CHARS 0x4000           /* BG12NBA $22: both layers' 4bpp tiles start at word $2000 */

static int u16(const uint8_t *w, int a) { return w[a] | w[a + 1] << 8; }

void smz_cave_init(SmzCave *c)
{
    memset(c, 0, sizeof *c);
    for (int i = 0; i < SMZ_CAVE_SLOTS; i++) c->r[i].room = -1;
}

int smz_cave_here(const uint8_t *w, size_t len, int *lx, int *ly)
{
    if (len < 0x10000 || w[0x10] != 0x07 || w[0x11] != 0 || !w[0x1B] || w[0x40C] != 0xFF) return -1;
    if (lx) *lx = u16(w, 0x22) & 0x1FF;
    if (ly) *ly = u16(w, 0x20) & 0x1FF;
    return u16(w, 0xA0) & 0x1FF;
}

int smz_cave_where(const int where[5], int *lx, int *ly)
{
    if (where[0] != 1 || !(where[1] & 2) || where[1] >> 2) return -1;   /* ALttP, indoors, no dungeon */
    *lx = where[3] & 0x1FF;
    *ly = where[4] & 0x1FF;
    return where[2] & 0x1FF;
}

static uint32_t checksum(const uint8_t *p, size_t n, uint32_t h)
{
    for (size_t i = 0; i + 4 <= n; i += 4) h = (h ^ (p[i] | p[i + 1] << 8 | p[i + 2] << 16 | (uint32_t)p[i + 3] << 24)) * 16777619u;
    return h;
}

/* One layer's tiles of one priority over what is drawn already (colour 0 is see-through). */
static void layer(uint8_t *pix, const uint8_t *map, const uint8_t *vram, size_t vl, int prio)
{
    for (int t = 0; t < 64 * 64; t++) {
        int e = map[2 * t] | map[2 * t + 1] << 8;
        if ((e >> 13 & 1) != prio) continue;
        size_t base = CHARS + (size_t)(e & 0x3FF) * 32;
        if (base + 32 > vl) continue;
        const uint8_t *tile = vram + base;
        int pal = (e >> 10 & 7) * 16, hf = e >> 14 & 1, vf = e >> 15 & 1;
        uint8_t *row0 = pix + (t >> 6) * 8 * SMZ_CAVE_PX + (t & 63) * 8;
        for (int y = 0; y < 8; y++) {
            int sy = vf ? 7 - y : y;
            int b0 = tile[sy * 2], b1 = tile[sy * 2 + 1], b2 = tile[16 + sy * 2], b3 = tile[16 + sy * 2 + 1];
            uint8_t *row = row0 + y * SMZ_CAVE_PX;
            for (int x = 0; x < 8; x++) {
                int bit = hf ? x : 7 - x;
                int v = (b0 >> bit & 1) | (b1 >> bit & 1) << 1 | (b2 >> bit & 1) << 2 | (b3 >> bit & 1) << 3;
                if (v) row[x] = (uint8_t)(pal + v);
            }
        }
    }
}

/* The quadrants the camera shows now (BG2 scroll, $E2 and $E8, over a 256 x 224 screen). A room's unused quadrants
 * still have walls drawn, so only the parts seen on screen are kept. */
static int seen_quads(const uint8_t *w)
{
    int x0 = u16(w, 0xE2) & 0x1FF, y0 = u16(w, 0xE8) & 0x1FF, x1 = x0 + 255, y1 = y0 + 223, q = 0;
    for (int qy = y0 >> 8; qy <= (y1 > 511 ? 1 : y1 >> 8); qy++)
        for (int qx = x0 >> 8; qx <= (x1 > 511 ? 1 : x1 >> 8); qx++) q |= 1 << (qy * 2 + qx);
    return q;
}

static void crop(SmzCaveRoom *r)
{
    r->x0 = r->quads & 5 ? 0 : 256; r->x1 = r->quads & 10 ? 512 : 256;
    r->y0 = r->quads & 3 ? 0 : 256; r->y1 = r->quads & 12 ? 512 : 256;
}

int smz_cave_capture(SmzCave *c, const uint8_t *w, size_t wl, const uint8_t *vram, size_t vl)
{
    int room = smz_cave_here(w, wl, NULL, NULL);
    if (wl >= 0x10000 && (!w[0x1B] || w[0x40C] != 0xFF)) c->visit++;   /* out of the cave: the next one is another group */
    if (room < 0 || !vram || vl < 0x10000) return -1;
    uint32_t sum = checksum(w + BG2_MAP, 0x2000, 2166136261u);
    sum = checksum(w + BG1_MAP, 0x2000, sum);
    sum = checksum(w + PALETTE, 0x100, sum);
    sum = checksum(vram + CHARS, 0x8000, sum);
    sum = checksum(w + 0x1C, 4, sum);
    c->clock++;
    int slot = -1, oldest = 0;
    for (int i = 0; i < SMZ_CAVE_SLOTS && slot < 0; i++) if (c->r[i].room == room) slot = i;
    for (int i = 1; i < SMZ_CAVE_SLOTS; i++) if (c->r[i].used < c->r[oldest].used) oldest = i;   /* a free slot was never used */
    if (slot < 0) { slot = oldest; c->r[slot].room = room; c->r[slot].sum = ~sum; c->r[slot].quads = 0; }
    SmzCaveRoom *r = &c->r[slot];
    r->used = c->clock;
    r->visit = c->visit;
    int q = r->quads | seen_quads(w);
    if (q != r->quads) { r->quads = q; crop(r); c->seq++; }
    if (r->sum == sum) return slot;
    r->sum = sum;
    for (int i = 0; i < 256; i++) {
        int v = u16(w, PALETTE + 2 * i);
        int R = (v & 31) * 255 / 31, G = (v >> 5 & 31) * 255 / 31, B = (v >> 10 & 31) * 255 / 31;
        r->pal[i] = 0xFF000000u | (uint32_t)R << 16 | (uint32_t)G << 8 | (uint32_t)B;
    }
    r->pal[0] = 0xFF000000u;
    memset(r->pix, 0, sizeof r->pix);
    /* back to front as mode 1 puts them; a layer only on the subscreen (fog, water) goes under the rest */
    int tm = w[0x1C], ts = w[0x1D];
    const uint8_t *bg1 = w + BG1_MAP, *bg2 = w + BG2_MAP;
    if (!(tm & 1) && (ts & 1)) { layer(r->pix, bg1, vram, vl, 0); layer(r->pix, bg1, vram, vl, 1); }
    if (!(tm & 2) && (ts & 2)) { layer(r->pix, bg2, vram, vl, 0); layer(r->pix, bg2, vram, vl, 1); }
    if (tm & 2) layer(r->pix, bg2, vram, vl, 0);
    if (tm & 1) layer(r->pix, bg1, vram, vl, 0);
    if (tm & 2) layer(r->pix, bg2, vram, vl, 1);
    if (tm & 1) layer(r->pix, bg1, vram, vl, 1);
    c->seq++;
    return slot;
}

int smz_cave_group(const SmzCave *c, int room, int out[SMZ_CAVE_SLOTS], int *x0, int *y0, int *x1, int *y1)
{
    int n = 0, in[SMZ_CAVE_SLOTS] = {0};
    for (int i = 0; i < SMZ_CAVE_SLOTS; i++) if (c->r[i].room == room && c->r[i].room >= 0) { in[i] = 1; out[n++] = i; }
    for (int grew = n; grew; ) {
        grew = 0;
        for (int i = 0; i < SMZ_CAVE_SLOTS; i++) {
            if (in[i] || c->r[i].room < 0 || c->r[i].visit != c->r[out[0]].visit) continue;
            int ci = c->r[i].room & 15, ri = c->r[i].room >> 4;
            for (int k = 0; k < n; k++) {
                int o = c->r[out[k]].room, d = (ci - (o & 15)) * (ci - (o & 15)) + (ri - (o >> 4)) * (ri - (o >> 4));
                if (d == 1) { in[i] = 1; out[n++] = i; grew = 1; break; }
            }
        }
    }
    *x0 = *y0 = 1 << 30; *x1 = *y1 = -(1 << 30);
    for (int k = 0; k < n; k++) {
        const SmzCaveRoom *r = &c->r[out[k]];
        int ox = (r->room & 15) * SMZ_CAVE_PX, oy = (r->room >> 4) * SMZ_CAVE_PX;
        if (ox + r->x0 < *x0) *x0 = ox + r->x0;
        if (oy + r->y0 < *y0) *y0 = oy + r->y0;
        if (ox + r->x1 > *x1) *x1 = ox + r->x1;
        if (oy + r->y1 > *y1) *y1 = oy + r->y1;
    }
    return n;
}

void smz_cave_argb(const SmzCaveRoom *r, uint32_t *out)
{
    for (int i = 0; i < SMZ_CAVE_PX * SMZ_CAVE_PX; i++) {
        int q = (i / SMZ_CAVE_PX >> 8) * 2 + (i % SMZ_CAVE_PX >> 8);
        out[i] = r->quads >> q & 1 ? r->pal[r->pix[i]] : 0;   /* a part of the room never on screen: see-through */
    }
}
