#include <stdio.h>
#include <string.h>
#include "smz3_coop_draw.h"
#include "smz3_coop_font.h"
#include "smz3_dungeonmaps.h"

static int rd16(const uint8_t *w, int a) { return w[a] | w[a + 1] << 8; }

static const uint32_t SEAT_RGB[4] = {0x4F9DE0, 0x5CC26B, 0xB07CE8, 0xE86A5A};   /* the tracker map's seat colours */

#define LINK_SHEET 0x80000   /* ALttP alone (LoROM): Link's sheet, palettes and gloves (core/ui/smz3_z3.c) */
#define LINK_PAL 0xDD308
#define LINK_GLOVES 0xDEDF5
#define SWORD_PAL 0xDD630    /* kPalette_Sword ($1B:D630): 3 colours a sword; kPalette_Shield ($1B:D648): 4 a shield */
#define SHIELD_PAL 0xDD648
#define SHEET_PTRS 0x4FF3    /* the sprite sheets' long addresses: bank bytes, high bytes 0xDF later, low bytes 0x1BE later */

const char *const SMZ_TUNIC_NAMES[SMZ_TUNICS] = {"Sprite's own", "Blue", "Green", "Purple", "Red", "Orange", "Yellow", "Lime",
                                                "Teal", "Cyan", "Navy", "Pink", "Magenta", "Brown", "White", "Black"};
static const uint32_t TUNIC_RGB[SMZ_TUNICS] = {0, 0x4F9DE0, 0x5CC26B, 0xB07CE8, 0xE86A5A, 0xF0902C, 0xF0D840, 0xA8E048,
                                               0x30B0A0, 0x58D8F0, 0x3048B0, 0xF098C8, 0xD048C0, 0x8C5A30, 0xF0F0F0, 0x303038};

int smz_tunic_value(int i)
{
    if (i <= 0 || i >= SMZ_TUNICS) return 0;
    uint32_t c = TUNIC_RGB[i];
    return 0x8000 | (int)((c >> 19 & 31) | (c >> 11 & 31) << 5 | (c >> 3 & 31) << 10);
}

const char *smz_tunic_name(int value)
{
    for (int i = 1; i < SMZ_TUNICS; i++)
        if (value && smz_tunic_value(i) == value) return SMZ_TUNIC_NAMES[i];
    return NULL;
}

void smz_draw_reset(SmzDraw *d)
{
    memset(d, 0, sizeof *d);
    for (int s = 0; s < 4; s++) d->gear_for[s] = -1;
}

void smz_draw_frame_end(SmzDraw *d, const uint8_t *w, size_t len)
{
    if (len < 0x18000) return;
    memcpy(d->cam[1], d->cam[0], sizeof d->cam[0]);
    d->cam[0][0] = rd16(w, 0xE2); d->cam[0][1] = rd16(w, 0xE8); d->cam[0][2] = rd16(w, 0x20);
    if (!d->have_cam) memcpy(d->cam[1], d->cam[0], sizeof d->cam[0]);
    d->have_cam = 1;
}

/* ---- base64 ---- */
static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

int smz_draw_my_block_b64(const uint8_t *rom, size_t rom_len, char *out, size_t cap)
{
    if (rom_len < 0x100000 || cap < SMZ_LINK_B64 + 1) return 0;
    static uint8_t b[SMZ_LINK_BLOCK];
    memcpy(b, rom + LINK_SHEET, 0x7000);
    memcpy(b + 0x7000, rom + LINK_PAL, 120);
    memcpy(b + 0x7000 + 120, rom + LINK_GLOVES, 4);
    int n = 0;
    for (int i = 0; i < SMZ_LINK_BLOCK; i += 3) {
        uint32_t v = (uint32_t)b[i] << 16 | (i + 1 < SMZ_LINK_BLOCK ? b[i + 1] << 8 : 0) | (i + 2 < SMZ_LINK_BLOCK ? b[i + 2] : 0);
        out[n++] = B64[v >> 18 & 63]; out[n++] = B64[v >> 12 & 63];
        out[n++] = i + 1 < SMZ_LINK_BLOCK ? B64[v >> 6 & 63] : '=';
        out[n++] = i + 2 < SMZ_LINK_BLOCK ? B64[v & 63] : '=';
    }
    out[n] = 0;
    return n;
}

static int b64v(char ch)
{
    const char *p = ch ? strchr(B64, ch) : NULL;
    return p ? (int)(p - B64) : -1;
}

int smz_draw_take_block(SmzDraw *d, int s, const char *hash, const char *b64)
{
    if (s < 0 || s >= 4 || !b64) return 0;
    static uint8_t b[SMZ_LINK_BLOCK];
    int n = 0;
    uint32_t acc = 0;
    int bits = 0;
    for (const char *p = b64; *p && *p != '='; p++) {
        int v = b64v(*p);
        if (v < 0) { if (*p == '\n' || *p == '\r' || *p == ' ' || *p == '"') continue; return 0; }
        acc = acc << 6 | (uint32_t)v;
        bits += 6;
        if (bits >= 8) { bits -= 8; if (n >= SMZ_LINK_BLOCK) return 0; b[n++] = (uint8_t)(acc >> bits); }
    }
    if (n != SMZ_LINK_BLOCK) return 0;
    memcpy(d->block[s], b, sizeof b);
    snprintf(d->block_of[s], sizeof d->block_of[s], "%s", hash ? hash : "");
    return 1;
}

int smz_draw_wanted(const SmzDraw *d, const SmzCoop *c)
{
    int want = 0;
    for (int s = 0; s < 4; s++)
        if (s != c->seat && c->in_room[s] && c->sprite[s][0] && strcmp(c->sprite[s], d->block_of[s])) want |= 1 << s;
    return want;
}

/* ---- the sword's and shield's tiles: the game decompresses sprite sheets $5E and $5F to $7F4000 and expands the
 * level's part to 4 bits a pixel at $7E9000 (zelda3 load_gfx.c DecompressSwordGraphics, DecompressShieldGraphics) ---- */
static void expand_3to4_high(uint8_t *dst, const uint8_t *buf, int src, int num)
{
    do {
        int src2 = src + 0x10;
        for (int n = 0; n < 8; n++) {
            int t = src >= 0 && src + 1 < 0xC00 ? buf[src] | buf[src + 1] << 8 : 0, u = src2 >= 0 && src2 < 0xC00 ? buf[src2] : 0;
            dst[0] = (uint8_t)t; dst[1] = (uint8_t)(t >> 8);
            int hi = (t | (t >> 8) | u) & 0xFF;
            dst[0x10] = (uint8_t)u; dst[0x11] = (uint8_t)hi;
            src += 2; src2 += 1; dst += 2;
        }
        dst += 16; src = src2;
        if (!((0x14000 + src) & 0x78)) src += 0x180;   /* the game tests the work RAM address ($7F4000 + src) */
    } while (--num);
}

static int sheet(const uint8_t *rom, size_t len, int n, uint8_t *out)
{
    size_t t = SHEET_PTRS + (rom[0x7FD9] == 0 ? 0x40 : 0) + (size_t)n;   /* 0x7FD9 (region) is 0 on the Japanese ROM */
    if (t + 0x1BE >= len) return 0;
    int ea = rom[t] << 16 | rom[t + 0xDF] << 8 | rom[t + 0x1BE];
    memset(out, 0, 0x600);
    return smz_z3_decompress(rom, len, ea, out, 0x600) > 0;
}

static void make_gear(SmzDraw *d, int s, int sword, int shield, const uint8_t *rom, size_t len)
{
    static const uint16_t SWORD_OFFS[5] = {0, 0, 0x120, 0x120, 0x120}, SHIELD_OFFS[4] = {0x660, 0x660, 0x6F0, 0x900};
    if (sword > 4) sword = 0;
    if (shield > 3) shield = 0;
    if (d->gear_for[s] == sword * 16 + shield) return;
    static uint8_t buf[0xC00];
    memset(d->gear[s], 0, sizeof d->gear[s]);
    if (!sheet(rom, len, 0x5E, buf) || !sheet(rom, len, 0x5F, buf + 0x600)) return;
    expand_3to4_high(d->gear[s] + 0x000, buf, SWORD_OFFS[sword], 12);
    expand_3to4_high(d->gear[s] + 0x180, buf, SWORD_OFFS[sword] + 0x180, 12);
    expand_3to4_high(d->gear[s] + 0x300, buf, SHIELD_OFFS[shield], 6);
    expand_3to4_high(d->gear[s] + 0x3C0, buf, SHIELD_OFFS[shield] + 0x180, 6);
    d->gear_for[s] = sword * 16 + shield;
}

/* ---- tiles ---- */
/* The OAM chars the game fills each frame from dma_source_addr_N (zelda3 nmi.c NMI_DoUpdates): N for each char of the
 * first two rows of sprite VRAM, -1 for a char that keeps what the room loaded. A pair's second char is the source + $20. */
static const int8_t CHAR_SRC[32] = {3, 3, 4, 4, 5, 6, 6, 7, 7, 8, 8, 9, 10, 10, -1, -1,
                                    0, 0, 1, 1, 2, 11, 11, 12, 12, 13, 13, 14, 15, 15, -1, -1};
static const int8_t CHAR_HALF[32] = {0, 1, 0, 1, 0, 0, 1, 0, 1, 0, 1, 0, 0, 1, 0, 0,
                                     0, 1, 0, 1, 0, 0, 1, 0, 1, 0, 1, 0, 0, 1, 0, 0};

/* The 32 bytes of 8x8 tile ch (name table nt) as the partner's game holds it, NULL when none. */
static const uint8_t *vram_tile(const uint8_t *vram, int nt, int ch)
{
    int word = 0x4000 + (nt ? 0x1000 : 0) + ch * 16;   /* the sprite chars at VRAM word $4000 (OBSEL) */
    return vram + (size_t)(word & 0x7FFF) * 2;
}

static const uint8_t *tile_of(const SmzDraw *d, int s, const uint8_t *p, int ch, int nt, const uint8_t *wram, const uint8_t *vram)
{
    if (!nt && ch < 0x20 && CHAR_SRC[ch] >= 0) {
        int src = rd16(p, SMZ_POSE_SRC + 2 * CHAR_SRC[ch]) + CHAR_HALF[ch] * 0x20;
        if (CHAR_SRC[ch] <= 5) {   /* bank $10: Link's sheet */
            int o = src - 0x8000;
            return o >= 0 && o + 32 <= 0x7000 ? d->block[s] + o : NULL;
        }
        if (src >= 0x9000 && src + 32 <= 0x9480) return d->gear[s] + (src - 0x9000);   /* the sword and shield, by the partner's levels */
        return src >= 0 && src + 32 <= 0x10000 ? wram + src : NULL;                    /* the items' tiles, the same in every game */
    }
    return vram ? vram_tile(vram, nt, ch) : NULL;
}

static uint32_t argb(int bgr)
{
    int r = bgr & 31, g = bgr >> 5 & 31, b = bgr >> 10 & 31;
    return 0xFF000000u | (uint32_t)(r << 3 | r >> 2) << 16 | (uint32_t)(g << 3 | g >> 2) << 8 | (uint32_t)(b << 3 | b >> 2);
}

static int lum(int bgr) { return (bgr & 31) * 3 + (bgr >> 5 & 31) * 6 + (bgr >> 10 & 31); }

static int shade(int bgr, int pct)
{
    int r = (bgr & 31) * pct / 100, g = (bgr >> 5 & 31) * pct / 100, b = (bgr >> 10 & 31) * pct / 100;
    return r | g << 5 | b << 10;
}

static void recolour(const uint8_t *pal, uint16_t out[16], int tunic);

/* The partner's 16 colours of palette 7 (Link): their mail's palette from their block, the gloves' colour at 13, and
 * the tunic colour over the entries that change with the mail. */
static void link_palette(const SmzDraw *d, int s, const uint8_t *p, int tunic, uint16_t out[16])
{
    const uint8_t *pal = d->block[s] + 0x7000, *gl = d->block[s] + 0x7000 + 120;
    int mail = p[SMZ_POSE_BUNNY] ? 3 : p[SMZ_POSE_MAIL] > 2 ? 0 : p[SMZ_POSE_MAIL];
    out[0] = 0;
    for (int i = 0; i < 15; i++) out[i + 1] = (uint16_t)rd16(pal, mail * 30 + i * 2);
    int g = p[SMZ_POSE_GLOVES];
    if (g == 1 || g == 2) out[13] = (uint16_t)rd16(gl, (g - 1) * 2);
    if ((tunic & 0x8000) && !p[SMZ_POSE_BUNNY]) recolour(pal, out, tunic);
}

/* Puts the tunic colour over the entries of a mail palette (out[1..15]) that change with the mail, in pal's three mails:
 * the brightest gets the colour, the others darker shades of it. */
static void recolour(const uint8_t *pal, uint16_t out[16], int tunic)
{
    int idx[15], n = 0;
    for (int i = 0; i < 15; i++)
        if (i + 1 != 13 && (rd16(pal, i * 2) != rd16(pal, 30 + i * 2) || rd16(pal, i * 2) != rd16(pal, 60 + i * 2))) idx[n++] = i + 1;
    for (int a = 0; a < n; a++)   /* brightest first */
        for (int b = a + 1; b < n; b++)
            if (lum(out[idx[b]]) > lum(out[idx[a]])) { int t = idx[a]; idx[a] = idx[b]; idx[b] = t; }
    for (int r = 0; r < n; r++) out[idx[r]] = (uint16_t)shade(tunic & 0x7FFF, r == 0 ? 100 : r == 1 ? 75 : 56);
}

void smz_tunic_wram(SmzDraw *d, uint8_t *wram, size_t len, const uint8_t *rom, size_t rom_len, int tunic)
{
    if (len < 0xF360 || rom_len < LINK_PAL + 120 || wram[0x56]) return;   /* not as the bunny: its own palette */
    const uint8_t *pal = rom + LINK_PAL;
    int mail = wram[0xF35B] > 2 ? 0 : wram[0xF35B];
    uint16_t orig[16], want[16], was[16];
    for (int i = 0; i < 15; i++) orig[i + 1] = (uint16_t)rd16(pal, mail * 30 + i * 2);
    memcpy(want, orig, sizeof want);
    memcpy(was, orig, sizeof was);
    if (tunic & 0x8000) recolour(pal, want, tunic);
    if (d->tunic_was & 0x8000) recolour(pal, was, d->tunic_was);
    d->tunic_was = tunic;
    for (int b = 0; b < 2; b++) {   /* the aux and main palette buffers ($7EC300, $7EC500), colours $F1-$FF */
        uint8_t *buf = wram + (b ? 0xC500 : 0xC300) + 0x1E2;
        int is_orig = 1, is_was = 1, is_want = 1;
        for (int i = 1; i < 16; i++) {
            if (i == 13) continue;   /* the gloves' colour */
            int c = rd16(buf, (i - 1) * 2);
            is_orig &= c == orig[i]; is_was &= c == was[i]; is_want &= c == want[i];
        }
        if (is_want || !(is_orig || is_was)) continue;   /* done, or the game is fading or flashing it */
        for (int i = 1; i < 16; i++)
            if (i != 13) { buf[(i - 1) * 2] = (uint8_t)want[i]; buf[(i - 1) * 2 + 1] = (uint8_t)(want[i] >> 8); }
        if (b) wram[0x15] = 1;   /* the NMI uploads the main buffer */
    }
}

static void gear_palette(const uint8_t *rom, size_t len, const uint8_t *p, const uint16_t *cgram, uint16_t out[16])
{
    for (int i = 0; i < 16; i++) out[i] = cgram ? cgram[128 + 5 * 16 + i] : 0;
    int sw = p[SMZ_POSE_SWORD], sh = p[SMZ_POSE_SHIELD];
    sw = sw && sw != 255 && sw <= 4 ? sw - 1 : 0;
    sh = sh && sh <= 3 ? sh - 1 : 0;
    if (len < 0xDD660) return;
    for (int i = 0; i < 3; i++) out[9 + i] = (uint16_t)rd16(rom, SWORD_PAL + sw * 6 + i * 2);
    for (int i = 0; i < 4; i++) out[12 + i] = (uint16_t)rd16(rom, SHIELD_PAL + sh * 8 + i * 2);
}

/* Decodes one 8x8 tile into the piece at (ox, oy), flipped as asked. */
static void put_tile(SmzPiece *pc, int ox, int oy, const uint8_t *t, const uint16_t pal[16], int hf, int vf, int size)
{
    if (!t) return;
    for (int y = 0; y < 8; y++)
        for (int x = 0; x < 8; x++) {
            int b = 7 - x, v = (t[y * 2] >> b & 1) | (t[y * 2 + 1] >> b & 1) << 1 | (t[16 + y * 2] >> b & 1) << 2 | (t[17 + y * 2] >> b & 1) << 3;
            if (!v) continue;
            int px = ox + x, py = oy + y;
            if (hf) px = size - 1 - px;
            if (vf) py = size - 1 - py;
            pc->px[py * 16 + px] = argb(pal[v]);
        }
}

/* ---- names ---- */
static int label(SmzPiece *out, int max, int cx, int y, const char *name, uint32_t rgb)
{
    int len = 0;
    char txt[24];
    for (const char *c = name; *c && len < 16; c++) txt[len++] = *c >= 32 && *c < 127 ? *c : '?';
    txt[len] = 0;
    if (!len) return 0;
    int w = len * SMZ_COOP_FONT_W + 2, h = SMZ_COOP_FONT_H + 2, x0 = cx - w / 2, n = 0;
    for (int bx = 0; bx < w && n < max; bx += 16, n++) {   /* 16 px wide strips */
        SmzPiece *pc = out + n;
        memset(pc, 0, sizeof *pc);
        pc->x = (int16_t)(x0 + bx); pc->y = (int16_t)y; pc->w = (uint8_t)(w - bx < 16 ? w - bx : 16); pc->h = (uint8_t)h;
        pc->prio = 3; pc->flags = SMZ_PIECE_LABEL;
        for (int py = 0; py < h; py++)
            for (int px = 0; px < pc->w; px++) {
                int gx = bx + px - 1, gy = py - 1, ink = 0, edge = 0;
                for (int dy = -1; dy <= 1; dy++)
                    for (int dx = -1; dx <= 1; dx++) {
                        int xx = gx + dx, yy = gy + dy, ci = xx >= 0 ? xx / SMZ_COOP_FONT_W : -1;
                        int on = ci >= 0 && ci < len && yy >= 0 && yy < SMZ_COOP_FONT_H &&
                                 (SMZ_COOP_FONT[txt[ci] - 32][yy] >> (xx % SMZ_COOP_FONT_W) & 1);
                        if (on && !dx && !dy) ink = 1; else if (on) edge = 1;
                    }
                pc->px[py * 16 + px] = ink ? 0xFF000000u | rgb : edge ? 0xFF101018u : 0;
            }
    }
    return n;
}

int smz_draw_partners(SmzDraw *d, const SmzCoop *c, const SmzPoses *ps, const uint8_t *w, size_t wl,
                      const uint8_t *vram, const uint16_t *cgram, const uint8_t *rom, size_t rom_len, int back,
                      int show_names, uint32_t now, SmzPiece *out, int max)
{
    if (wl < 0x18000 || !rom || rom_len < 0xE0000 || !d->have_cam) return 0;
    const int *cam = d->cam[back ? 1 : 0];
    int order[4], n = 0, made = 0;
    for (int s = 0; s < 4; s++)
        if (s != c->seat && d->block_of[s][0] && smz_pose_near(ps, s, w, now)) order[n++] = s;
    /* back to front: the game draws lower sprites over higher ones */
    for (int a = 0; a < n; a++)
        for (int b = a + 1; b < n; b++)
            if (rd16(ps->of[order[b]], SMZ_POSE_Y) < rd16(ps->of[order[a]], SMZ_POSE_Y)) { int t = order[a]; order[a] = order[b]; order[b] = t; }
    for (int k = 0; k < n; k++) {
        int s = order[k];
        const uint8_t *p = ps->of[s];
        make_gear(d, s, p[SMZ_POSE_SWORD], p[SMZ_POSE_SHIELD], rom, rom_len);
        uint16_t lpal[16], gpal[16], opal[16];
        link_palette(d, s, p, c->tunic[s], lpal);
        gear_palette(rom, rom_len, p, cgram, gpal);
        int x, y;
        smz_pose_at(ps, s, now, &x, &y);
        int sx = x - cam[0], sy = y - cam[1], under = y < cam[2], top = 999;
        for (int e = p[SMZ_POSE_COUNT] - 1; e >= 0 && made < max; e--) {   /* the run's later entries are under the earlier */
            const uint8_t *g = p + SMZ_POSE_ENTRIES + 5 * e;
            int ex = sx + (int8_t)g[0], ey = sy + (int8_t)g[1], ch = g[2], attr = g[3], big = g[4] & 2, size = big ? 16 : 8;
            if (ex <= -size || ex >= 256 || ey <= -size || ey >= 240) continue;
            int pal = attr >> 1 & 7;
            const uint16_t *use = pal == 7 ? lpal : pal == 5 ? gpal : opal;
            if (pal != 7 && pal != 5) for (int i = 0; i < 16; i++) opal[i] = cgram ? cgram[128 + pal * 16 + i] : 0;
            SmzPiece *pc = out + made++;
            memset(pc, 0, sizeof *pc);
            pc->x = (int16_t)ex; pc->y = (int16_t)ey; pc->w = pc->h = (uint8_t)size;
            pc->prio = (uint8_t)(attr >> 4 & 3); pc->flags = under ? SMZ_PIECE_UNDER_LINK : 0;
            int hf = attr & 0x40, vf = attr & 0x80, nt = attr & 1;
            for (int ty = 0; ty < size / 8; ty++)
                for (int tx = 0; tx < size / 8; tx++)
                    put_tile(pc, tx * 8, ty * 8, tile_of(d, s, p, (ch + tx + ty * 16) & 0xFF, nt, w, vram), use, hf, vf, size);
            if (ey < top) top = ey;
        }
        const uint8_t *ob = ps->objs[s];   /* the partner's objects, from this player's own sheets and colours */
        if (ps->objs_at[s] && now - ps->objs_at[s] < SMZ_OBJS_STALE_MS && ps->objs_len[s] >= SMZ_OBJS_ENTRIES && vram) {
            int ocx = rd16(ob, SMZ_OBJS_CAMX) - cam[0], ocy = rd16(ob, SMZ_OBJS_CAMY) - cam[1];
            for (int e = ob[SMZ_OBJS_COUNT] - 1; e >= 0 && made < max; e--) {
                const uint8_t *g = ob + SMZ_OBJS_ENTRIES + 5 * e;
                int ox = g[0] | (g[4] & 1) << 8, oy = g[1], ch = g[2], attr = g[3], size = g[4] & 2 ? 16 : 8;
                if (ox >= 256) ox -= 512;
                if (oy >= 0xE0) oy -= 256;
                int ex = ocx + ox, ey = ocy + oy, pal = attr >> 1 & 7;
                if (ex <= -size || ex >= 256 || ey <= -size || ey >= 240) continue;
                for (int i = 0; i < 16; i++) opal[i] = cgram ? cgram[128 + pal * 16 + i] : 0;
                SmzPiece *pc = out + made++;
                memset(pc, 0, sizeof *pc);
                pc->x = (int16_t)ex; pc->y = (int16_t)ey; pc->w = pc->h = (uint8_t)size;
                pc->prio = (uint8_t)(attr >> 4 & 3);
                int nt = attr & 1;
                for (int ty = 0; ty < size / 8; ty++)
                    for (int tx = 0; tx < size / 8; tx++)
                        put_tile(pc, tx * 8, ty * 8, vram_tile(vram, nt, (ch + tx + ty * 16) & 0xFF), opal, attr & 0x40, attr & 0x80, size);
            }
        }
        if (show_names && c->label[s] && c->names[s][0] && top < 999 && made < max) {
            made += label(out + made, max - made, sx + 8, top - SMZ_COOP_FONT_H - 3, c->names[s], SEAT_RGB[s]);
        }
    }
    return made;
}
