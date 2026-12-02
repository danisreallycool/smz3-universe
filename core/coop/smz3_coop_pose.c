#include <string.h>
#include "smz3_coop_pose.h"

static int rd16(const uint8_t *w, int a) { return w[a] | w[a + 1] << 8; }
static void wr16(uint8_t *w, int a, int v) { w[a] = (uint8_t)v; w[a + 1] = (uint8_t)(v >> 8); }

/* dma_source_addr_0-15 in work RAM (zelda3 variables.h) */
static const uint16_t SRC_AT[16] = {0xACE, 0xAD2, 0xAD6, 0xACC, 0xAD0, 0xAD4, 0xAC0, 0xAC4,
                                    0xAC8, 0xAE0, 0xAD8, 0xAC2, 0xAC6, 0xACA, 0xAE2, 0xADA};

static int is_gear(int ch) { return (ch >= 0x05 && ch <= 0x08) || (ch >= 0x15 && ch <= 0x18); }
/* the shadow's chars in the misc sheet, which every room keeps (the lifted shadow's $28/$38 are follower cells) */
static int is_shadow(int ch) { return ch == 0x6C || ch == 0x6E || ch == 0x7E; }

void smz_pose_reset(SmzPoses *p)
{
    memset(p, 0, sizeof *p);
    p->snap_area = p->torch_room = -1;
    for (int s = 0; s < 4; s++) p->cells_area[s] = p->pt_room[s] = -1;
}

static int shown_now(const uint8_t *w)
{
    int module = w[0x10];
    return (module == 0x07 || module == 0x09 || module == 0x0B) && w[0x11] == 0;
}

static int where_now(const uint8_t *w) { return w[0x1B] ? rd16(w, 0xA0) : w[0x8A]; }

int smz_pose_mine(const uint8_t *w, size_t len, uint8_t m[SMZ_POSE_MAX])
{
    if (len < 0x18000) return 0;
    m[SMZ_POSE_KIND] = SMZ_FAST_POSE;
    wr16(m, SMZ_POSE_X, rd16(w, 0x22)); wr16(m, SMZ_POSE_Y, rd16(w, 0x20)); m[SMZ_POSE_LAYER] = w[0xEE];
    m[SMZ_POSE_INDOORS] = (uint8_t)(w[0x1B] != 0); wr16(m, SMZ_POSE_WHERE, where_now(w));
    m[SMZ_POSE_DARK] = (uint8_t)((w[0xF3CA] & 0x40) != 0); m[SMZ_POSE_SHOWN] = (uint8_t)shown_now(w);
    m[SMZ_POSE_MAIL] = w[0xF35B]; m[SMZ_POSE_GLOVES] = w[0xF354]; m[SMZ_POSE_SWORD] = w[0xF359]; m[SMZ_POSE_SHIELD] = w[0xF35A];
    m[SMZ_POSE_BUNNY] = w[0x2E0]; wr16(m, SMZ_POSE_FRAME, rd16(w, 0x100) >> 1);
    for (int i = 0; i < 16; i++) wr16(m, SMZ_POSE_SRC + 2 * i, rd16(w, SRC_AT[i]));
    int n = 0, first = rd16(w, 0x352) >> 2;   /* Link's run in the OAM buffer */
    int lx = (uint8_t)(rd16(w, 0x22) - rd16(w, 0xE2)), ly = (uint8_t)(rd16(w, 0x20) - rd16(w, 0xE8));
    for (int k = 0; k < SMZ_POSE_N && first + k < 128; k++) {
        const uint8_t *e = w + 0x800 + (first + k) * 4;
        int ext = w[0xA20 + first + k];
        if (e[1] >= 0xE0 || (ext & 1)) continue;   /* hidden, or off the screen's left */
        uint8_t *g = m + SMZ_POSE_ENTRIES + 5 * n++;
        g[0] = (uint8_t)(e[0] - lx); g[1] = (uint8_t)(e[1] - ly); g[2] = e[2]; g[3] = e[3]; g[4] = (uint8_t)(ext & 2);
    }
    m[SMZ_POSE_COUNT] = (uint8_t)n;
    return SMZ_POSE_ENTRIES + 5 * n;
}

int smz_objs_mine(const uint8_t *w, size_t len, uint8_t m[SMZ_FAST_MAX])
{
    if (len < 0x18000) return 0;
    m[0] = SMZ_FAST_OBJECTS;
    wr16(m, SMZ_OBJS_CAMX, rd16(w, 0xE2)); wr16(m, SMZ_OBJS_CAMY, rd16(w, 0xE8));
    int n = 0, receipt = 0;
    if (w[0x17B90] && w[0x17B92] == w[0x1A] && shown_now(w)) {   /* the hook marked this frame's entries */
        for (int i = 0; i < 10; i++) if (w[0xC4A + i] == 0x22) receipt = 1;
        for (int e = 0; e < 128 && n < SMZ_OBJS_N; e++) {
            if (!(w[0x17B80 + (e >> 3)] >> (e & 7) & 1)) continue;
            const uint8_t *o = w + 0x800 + e * 4;
            if (o[1] == 0xF0 || (receipt && !(o[3] & 1) && (o[2] & 0xEE) == 0x24)) continue;
            uint8_t *g = m + SMZ_OBJS_ENTRIES + 5 * n++;
            g[0] = o[0]; g[1] = o[1]; g[2] = o[2]; g[3] = o[3]; g[4] = (uint8_t)(w[0xA20 + e] & 3);
        }
    }
    m[SMZ_OBJS_COUNT] = (uint8_t)n;
    return SMZ_OBJS_ENTRIES + 5 * n;
}

void smz_objs_gate(const SmzPoses *ps, uint8_t *w, size_t len, int my_seat, uint32_t now)
{
    if (len < 0x18000) return;
    int near = 0;
    for (int s = 0; s < 4 && !near; s++) near = s != my_seat && smz_pose_near(ps, s, w, now);
    w[0x17B90] = (uint8_t)near;
}

/* The sounds the player and their items make (zelda3 player.c and ancilla.c), by port: enemies' are not sent. */
static const uint64_t SFX_PORT2 = 1ull << 0x05 | 1ull << 0x08 | 1ull << 0x09 | 1ull << 0x0A | 1ull << 0x0C | 1ull << 0x0E |
    1ull << 0x10 | 1ull << 0x12 | 1ull << 0x13 | 1ull << 0x14 | 1ull << 0x15 | 1ull << 0x1A | 1ull << 0x1B | 1ull << 0x1C |
    1ull << 0x1D | 1ull << 0x20 | 1ull << 0x21 | 1ull << 0x22 | 1ull << 0x23 | 1ull << 0x24 | 1ull << 0x25 | 1ull << 0x26 |
    1ull << 0x28 | 1ull << 0x2A | 1ull << 0x2C | 1ull << 0x30 | 1ull << 0x31 | 1ull << 0x32 | 1ull << 0x33 | 1ull << 0x35 |
    1ull << 0x37 | 1ull << 0x3C;
static const uint64_t SFX_PORT3 = 1ull << 0x01 | 1ull << 0x03 | 1ull << 0x0A | 1ull << 0x0D | 1ull << 0x0F | 1ull << 0x13 |
    1ull << 0x1B | 1ull << 0x1E | 1ull << 0x1F | 1ull << 0x23 | 1ull << 0x2A | 1ull << 0x2B | 1ull << 0x2D | 1ull << 0x2E |
    1ull << 0x30 | 1ull << 0x32;

int smz_sfx_mine(SmzPoses *p, uint8_t *w, size_t len, uint8_t msg[SMZ_FAST_MAX], int msg_len)
{
    if (len < 0x18000) return msg_len;
    int k = w[0x17AD0] > SMZ_SFX_N ? SMZ_SFX_N : w[0x17AD0];
    w[0x17AD0] = 0;
    if (!msg_len) { msg[0] = SMZ_FAST_SOUND; msg[1] = 0; }
    for (int i = 0; i < k; i++) {
        int port = w[0x17AD1 + 2 * i], v = w[0x17AD2 + 2 * i], e;
        for (e = 0; e < p->echo_n; e++) if (p->echo[e][0] == port && (p->echo[e][1] & 0x3F) == (v & 0x3F)) break;
        if (e < p->echo_n) { p->echo[e][2] = 0xFF; continue; }   /* a partner's sound this host played */
        uint64_t ok = port == 2 ? SFX_PORT2 : port == 3 ? SFX_PORT3 : 0;
        if (!(ok >> (v & 0x3F) & 1) || msg[1] >= SMZ_SFX_N || !shown_now(w)) continue;
        msg[2 + 2 * msg[1]] = (uint8_t)port; msg[3 + 2 * msg[1]] = (uint8_t)(v & 0x3F); msg[1]++;
    }
    int keep = 0;   /* each played sound is looked for in the ring for two frames */
    for (int e = 0; e < p->echo_n; e++) if (p->echo[e][2] < 1) { memcpy(p->echo[keep], p->echo[e], 3); p->echo[keep++][2]++; }
    p->echo_n = keep;
    return msg[1] ? 2 + 2 * msg[1] : 0;
}

void smz_sfx_play(SmzPoses *p, uint8_t *w, size_t len, int my_seat, uint32_t now)
{
    if (len < 0x18000) return;
    for (int s = 0; s < 4; s++) {
        if (s == my_seat || !p->sfx_n[s]) continue;
        if (p->sfx_off || !smz_pose_near(p, s, w, now)) { p->sfx_n[s] = 0; continue; }
        int x, y, keep = 0;
        smz_pose_at(p, s, now, &x, &y);
        int d = (uint16_t)(x - (rd16(w, 0xE2) + 80)), pan = d >= 80 ? ((int16_t)d >= 0 ? 0x40 : 0x80) : 0;   /* CalculateSfxPan */
        for (int i = 0; i < p->sfx_n[s]; i++) {
            uint8_t *q = p->sfx[s][i];
            int at = q[0] == 2 ? 0x12E : 0x12F;
            if (!w[at] && p->echo_n < SMZ_SFX_N) {
                w[at] = (uint8_t)(q[1] | pan);
                p->echo[p->echo_n][0] = q[0]; p->echo[p->echo_n][1] = w[at]; p->echo[p->echo_n++][2] = 0;
            } else if (!q[2]++) memcpy(p->sfx[s][keep++], q, 3);   /* the game's own sound first: one frame later, or never */
        }
        p->sfx_n[s] = keep;
    }
}

/* The co-op ROM's overworld steps (live_open.asm, smz3_coop.c): 4 draws the listed cells without the secret's sound. */
#define OW_STEP 0x1778A
#define OW_AREA 0x1778B
#define OW_COUNT 0x1778C
#define OW_NEXT 0x1778E
#define OW_CELLS 0x17800
#define OW_MAX 0x150
#define TORCH_ASK 0x17AF0   /* $7F7AF0: $C0 | t, the ROM lights torch t with the game's own routine (LiveTorch) */

static int outdoors_now(const uint8_t *w) { return w[0x10] == 0x09 && w[0x11] == 0 && !w[0x1B]; }

int smz_cells_mine(SmzPoses *p, const uint8_t *w, size_t len, uint8_t msg[SMZ_FAST_MAX], int msg_len)
{
    if (len < 0x18000 || !outdoors_now(w)) { p->snap_area = -1; return 0; }
    int area = w[0x8A];
    if (area != p->snap_area) { memcpy(p->snap, w + 0x2000, sizeof p->snap); p->snap_area = area; return 0; }   /* the area just loaded */
    if (!msg_len || msg[1] != area) { msg[0] = SMZ_FAST_CELLS; msg[1] = (uint8_t)area; msg[2] = 0; }
    int quiet = w[OW_STEP] != 0;   /* a partner's event or cells being drawn here: taken, not sent */
    for (int i = 0; i < (int)sizeof p->snap; i += 2) {
        if (w[0x2000 + i] == p->snap[i] && w[0x2001 + i] == p->snap[i + 1]) continue;
        if (!quiet && msg[2] >= SMZ_CELLS_N) break;   /* the rest go in the next message */
        p->snap[i] = w[0x2000 + i]; p->snap[i + 1] = w[0x2001 + i];
        if (quiet) continue;
        uint8_t *g = msg + 3 + 4 * msg[2]++;
        wr16(g, 0, i); wr16(g, 2, rd16(w, 0x2000 + i));
    }
    return msg[2] ? 3 + 4 * msg[2] : 0;
}

void smz_cells_play(SmzPoses *p, uint8_t *w, size_t len)
{
    if (len < 0x18000) return;
    int area = w[0x8A], out = outdoors_now(w), n = 0;
    if (!out || w[OW_STEP] || p->snap_area != area) {   /* later, unless the player went elsewhere */
        for (int s = 0; s < 4; s++) if (!out || p->cells_area[s] != area) p->cells_n[s] = 0;
        return;
    }
    int a = area & 0x3F, ox = (a & 7) << 9, oy = (a >> 3) << 9, cx = rd16(w, 0xE2), cy = rd16(w, 0xE8);
    for (int s = 0; s < 4; s++) {
        for (int k = 0; k < p->cells_n[s] && p->cells_area[s] == area; k++) {
            int i = p->cells[s][k][0], v = p->cells[s][k][1];
            if (i < 0 || i >= 0x2000 || (i & 1) || rd16(w, 0x2000 + i) == v) continue;
            wr16(w, 0x2000 + i, v);
            p->snap[i] = (uint8_t)v; p->snap[i + 1] = (uint8_t)(v >> 8);
            int m = rd16(w, 0x4AC);   /* Overworld_Memorize_Map16_Change: kept through a building's visit */
            if (v != 0xDC5 && v != 0xDC9 && m + 2 <= 0x180) { wr16(w, 0xF800 + m, i); wr16(w, 0xFA00 + m, v); wr16(w, 0x4AC, m + 2); }
            int x = ox + (i / 2 & 63) * 16, y = oy + (i / 128) * 16;
            if (n < OW_MAX && x + 16 > cx - 16 && x < cx + 272 && y + 16 > cy - 16 && y < cy + 240) wr16(w, OW_CELLS + 2 * n++, i);
        }
        p->cells_n[s] = 0;
    }
    if (!n) return;
    wr16(w, OW_COUNT, n); wr16(w, OW_NEXT, 0);
    w[OW_AREA] = (uint8_t)area;
    w[OW_STEP] = 4;
}

static int in_room_now(const uint8_t *w) { return w[0x10] == 0x07 && w[0x1B]; }
static int torch_lit(const uint8_t *w, int t) { return rd16(w, 0x540 + 2 * ((rd16(w, 0x478) >> 1) + t)) & 0x8000; }

int smz_torch_mine(SmzPoses *p, const uint8_t *w, size_t len, uint8_t m[SMZ_TORCH_LEN], uint32_t now)
{
    if (len < 0x18000) return 0;
    int room = in_room_now(w) ? rd16(w, 0xA0) : -1;
    if (room != p->torch_room) {
        p->torch_room = room; p->torch_mine = p->torch_sent = p->torch_partner = 0;
        memcpy(p->torch_was, w + 0x4F0, 16);
        return 0;
    }
    if (room < 0) return 0;
    for (int t = 0; t < 16; t++) {
        int tm = w[0x4F0 + t], bit = 1 << t;
        if (!p->torch_was[t] && tm && !(p->torch_partner & bit)) p->torch_mine |= (uint16_t)bit;   /* lit here, by this player */
        if (!tm) { p->torch_mine &= (uint16_t)~bit; p->torch_partner &= (uint16_t)~bit; }
        p->torch_was[t] = (uint8_t)tm;
    }
    if (!(p->torch_mine ? now - p->torch_at >= SMZ_TORCH_MS : p->torch_sent != 0)) return 0;
    m[0] = SMZ_FAST_TORCHES; wr16(m, 1, room); wr16(m, 3, p->torch_mine);
    memcpy(m + 5, w + 0x4F0, 16);
    p->torch_sent = p->torch_mine; p->torch_at = now;
    return SMZ_TORCH_LEN;
}

void smz_torch_play(SmzPoses *p, uint8_t *w, size_t len, int my_seat, uint32_t now)
{
    if (len < 0x18000 || p->torch_room < 0 || w[0x11]) return;
    for (int s = 0; s < 4; s++) {
        if (s == my_seat || !p->pt_new[s]) continue;
        if (p->pt_room[s] != p->torch_room || now - p->pt_at[s] > SMZ_TORCH_STALE_MS) { p->pt_new[s] = 0; continue; }
        uint16_t lit = p->pt_mask[s] & ~p->torch_mine, gone = p->pt_was[s] & ~p->pt_mask[s] & p->torch_partner;
        int asked = 0;
        for (int t = 0; t < 16; t++) {
            int bit = 1 << t;
            if (lit & bit) {
                if (w[0x4F0 + t]) { w[0x4F0 + t] = p->pt_timer[s][t] ? p->pt_timer[s][t] : 1; p->torch_partner |= (uint16_t)bit; }
                else if (!torch_lit(w, t)) {   /* one a frame: the ROM lights it as if this player had */
                    if (w[TORCH_ASK]) { asked = 1; continue; }
                    w[TORCH_ASK] = (uint8_t)(0xC0 | t);
                    p->torch_partner |= (uint16_t)bit;
                    if (p->echo_n < SMZ_SFX_N) { p->echo[p->echo_n][0] = 2; p->echo[p->echo_n][1] = 0x2A; p->echo[p->echo_n++][2] = 0; }
                    asked = 1;
                }
            }
            if ((gone & bit) && w[0x4F0 + t] > 1) w[0x4F0 + t] = 1;   /* out there: out here at the next tick */
        }
        if (!asked) { p->pt_was[s] = p->pt_mask[s]; p->pt_new[s] = 0; }
    }
}

int smz_fast_in(SmzPoses *p, const uint8_t *in, int n, uint32_t now)
{
    if (n < 2 || n > SMZ_FAST_MAX + 1 || in[0] >= 4) return 0;
    int s = in[0], kind = in[1];
    const uint8_t *m = in + 1;
    if (kind != SMZ_FAST_POSE) {
        if (kind < SMZ_FAST_OBJECTS || kind > SMZ_FAST_SOUND) return 0;
        if (kind == SMZ_FAST_OBJECTS) {
            if (n - 1 < SMZ_OBJS_ENTRIES || m[SMZ_OBJS_COUNT] > SMZ_OBJS_N || n - 1 < SMZ_OBJS_ENTRIES + 5 * m[SMZ_OBJS_COUNT]) return 0;
            memcpy(p->objs[s], m, (size_t)n - 1); p->objs_len[s] = n - 1; p->objs_at[s] = now ? now : 1;
        }
        if (kind == SMZ_FAST_CELLS && n - 1 >= 3 && m[2] <= SMZ_CELLS_N && n - 1 >= 3 + 4 * m[2]) {
            if (p->cells_area[s] != m[1]) { p->cells_area[s] = m[1]; p->cells_n[s] = 0; }
            for (int i = 0; i < m[2] && p->cells_n[s] < SMZ_CELLS_N; i++) {
                p->cells[s][p->cells_n[s]][0] = (uint16_t)rd16(m, 3 + 4 * i);
                p->cells[s][p->cells_n[s]++][1] = (uint16_t)rd16(m, 5 + 4 * i);
            }
        }
        if (kind == SMZ_FAST_TORCHES && n - 1 >= SMZ_TORCH_LEN) {
            int room = rd16(m, 1);
            if (room != p->pt_room[s]) p->pt_was[s] = 0;
            p->pt_room[s] = room; p->pt_mask[s] = (uint16_t)rd16(m, 3);
            memcpy(p->pt_timer[s], m + 5, 16);
            p->pt_at[s] = now ? now : 1; p->pt_new[s] = 1;
        }
        if (kind == SMZ_FAST_SOUND && n - 1 >= 2 && n - 1 >= 2 + 2 * m[1])
            for (int i = 0; i < m[1] && p->sfx_n[s] < SMZ_SFX_N; i++) {
                int port = m[2 + 2 * i];
                if (port != 2 && port != 3) continue;
                uint8_t *q = p->sfx[s][p->sfx_n[s]++];
                q[0] = (uint8_t)port; q[1] = m[3 + 2 * i] & 0x3F; q[2] = 0;
            }
        return kind;
    }
    if (n - 1 < SMZ_POSE_ENTRIES || n - 1 > SMZ_POSE_MAX || m[SMZ_POSE_COUNT] > SMZ_POSE_N || n - 1 < SMZ_POSE_ENTRIES + 5 * m[SMZ_POSE_COUNT]) return 0;
    const uint8_t *was = p->of[s];
    int x = rd16(m, SMZ_POSE_X), y = rd16(m, SMZ_POSE_Y), dx = x - rd16(was, SMZ_POSE_X), dy = y - rd16(was, SMZ_POSE_Y);
    int glide = p->at[s] && was[SMZ_POSE_INDOORS] == m[SMZ_POSE_INDOORS] && rd16(was, SMZ_POSE_WHERE) == rd16(m, SMZ_POSE_WHERE)
                && dx > -48 && dx < 48 && dy > -48 && dy < 48;
    p->px[s] = glide ? rd16(was, SMZ_POSE_X) : x; p->py[s] = glide ? rd16(was, SMZ_POSE_Y) : y;   /* a new room or a jump: no glide */
    p->pat[s] = p->at[s];
    memcpy(p->of[s], m, (size_t)n - 1);
    p->len[s] = n - 1;
    p->at[s] = now ? now : 1;
    return kind;
}

int smz_pose_near(const SmzPoses *ps, int s, const uint8_t *w, uint32_t now)
{
    const uint8_t *p = ps->of[s];
    if (!ps->at[s] || now - ps->at[s] > SMZ_POSE_STALE_MS || !p[SMZ_POSE_SHOWN] || !shown_now(w)) return 0;
    int indoors = w[0x1B] != 0, dark = (w[0xF3CA] & 0x40) != 0;
    return p[SMZ_POSE_INDOORS] == indoors && rd16(p, SMZ_POSE_WHERE) == where_now(w) && (indoors || p[SMZ_POSE_DARK] == dark);
}

/* The messages come every SMZ_POSE_MS or so: the partner goes from the one before to the latest over that time, one
 * message behind, instead of jumping at each. */
void smz_pose_at(const SmzPoses *ps, int s, uint32_t now, int *x, int *y)
{
    const uint8_t *p = ps->of[s];
    int span = (int)(ps->at[s] - ps->pat[s]), t = (int)(now - ps->at[s]);
    *x = rd16(p, SMZ_POSE_X); *y = rd16(p, SMZ_POSE_Y);
    if (span < 16) span = 16;
    if (span > 200) span = 200;
    if (t < span) { *x = ps->px[s] + (*x - ps->px[s]) * t / span; *y = ps->py[s] + (*y - ps->py[s]) * t / span; }
}

void smz_pose_apply(SmzPoses *ps, uint8_t *w, size_t len, int my_seat, uint32_t now)
{
    if (len < 0x18000) return;
    int pick = -1;
    for (int i = 1; i <= 4 && pick < 0; i++) {   /* the next seat after last frame's that shares the room */
        int s = (ps->turn + i) & 3;
        if (s != my_seat && smz_pose_near(ps, s, w, now)) pick = s;
    }
    if (pick < 0) { w[0x17700] = 0; return; }
    ps->turn = pick;
    const uint8_t *p = ps->of[pick];
    int x, y;
    smz_pose_at(ps, pick, now, &x, &y);
    wr16(w, 0x17710, x); wr16(w, 0x17712, y); w[0x17714] = p[SMZ_POSE_LAYER];
    wr16(w, 0x17716, rd16(p, SMZ_POSE_FRAME)); w[0x17718] = (uint8_t)pick;
    /* the puppet's block: the sword's and shield's rows (dma_source_addr_6, 11, 7, 12), then the gear and shadow
     * entries, those in front of the body first. The sword's tiles go to the follower's chars $24-$25/$34-$35, the
     * shield's to the pushed block's $0C-$0D/$1C-$1D; the shadow keeps its chars. */
    static const int ROWS[4] = {6, 11, 7, 12};
    for (int i = 0; i < 4; i++) wr16(w, 0x17730 + 2 * i, rd16(p, SMZ_POSE_SRC + 2 * ROWS[i]));
    int ng = 0, flags = 0, order[SMZ_POSE_N], behind[SMZ_POSE_N], body = 0, nf = 0;
    for (int k = 0; k < p[SMZ_POSE_COUNT]; k++) {
        int ch = p[SMZ_POSE_ENTRIES + 5 * k + 2], attr = p[SMZ_POSE_ENTRIES + 5 * k + 3];
        if (!is_gear(ch) && !is_shadow(ch)) { if (ch < 0x20 && !(attr & 1)) body = 1; continue; }
        if (ng < 8) { behind[ng] = body; order[ng++] = k; }
    }
    int o = 0, sorted[8];
    for (int k = 0; k < ng; k++) if (!behind[k]) sorted[o++] = order[k];
    nf = o;
    for (int k = 0; k < ng; k++) if (behind[k]) sorted[o++] = order[k];
    for (int k = 0; k < ng; k++) {
        const uint8_t *g = p + SMZ_POSE_ENTRIES + 5 * sorted[k];
        int ch = g[2];
        uint8_t *d = w + 0x17750 + 5 * k;
        d[0] = g[0]; d[1] = g[1]; d[2] = (uint8_t)ch; d[3] = g[3]; d[4] = g[4];
        if (!is_gear(ch)) continue;
        int sword = (ch & 0x0F) <= 0x06;
        flags |= sword ? 1 : 2;
        d[2] = (uint8_t)(sword ? (ch & 0x10) + 0x24 + (ch & 0x0F) - 0x05 : (ch & 0x10) + 0x0C + (ch & 0x0F) - 0x07);
    }
    w[0x17738] = (uint8_t)ng; w[0x17739] = (uint8_t)flags; w[0x1773A] = (uint8_t)nf;
    w[0x17700] = 0x07;
}
