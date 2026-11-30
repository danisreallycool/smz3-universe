#include <string.h>
#include "smz3_coop_pose.h"

static int rd16(const uint8_t *w, int a) { return w[a] | w[a + 1] << 8; }
static void wr16(uint8_t *w, int a, int v) { w[a] = (uint8_t)v; w[a + 1] = (uint8_t)(v >> 8); }

static int is_gear(int ch) { return (ch >= 0x05 && ch <= 0x08) || (ch >= 0x15 && ch <= 0x18); }
/* the shadow's chars in the misc sheet, which every room keeps (the lifted shadow's $28/$38 are follower cells) */
static int is_shadow(int ch) { return ch == 0x6C || ch == 0x6E || ch == 0x7E; }

void smz_pose_reset(SmzPoses *p) { memset(p, 0, sizeof *p); }

int smz_pose_mine(const uint8_t *w, size_t len, uint8_t m[SMZ_POSE_MAX])
{
    if (len < 0x18000) return 0;
    int module = w[0x10], shown = (module == 0x07 || module == 0x09 || module == 0x0B) && w[0x11] == 0;
    int indoors = w[0x1B] != 0, where = indoors ? rd16(w, 0xA0) : w[0x8A], dark = (w[0xF3CA] & 0x40) != 0;
    wr16(m, 0, rd16(w, 0x22)); wr16(m, 2, rd16(w, 0x20)); m[4] = w[0xEE];
    wr16(m, 5, rd16(w, 0x100) >> 1); m[7] = (uint8_t)indoors; wr16(m, 8, where); m[10] = (uint8_t)dark; m[11] = (uint8_t)shown;
    memcpy(m + SMZ_POSE_LEN, w + 0xAC0, 8);   /* dma_source_addr_6/11 (sword), 7/12 (shield) */
    int n = 0, first = rd16(w, 0x352) >> 2;   /* Link's run in the OAM buffer */
    int lx = (uint8_t)(rd16(w, 0x22) - rd16(w, 0xE2)), ly = (uint8_t)(rd16(w, 0x20) - rd16(w, 0xE8));
    int body = 0;   /* a body entry came first: what follows is drawn behind the body */
    for (int k = 0; k < 12 && n < SMZ_POSE_GEAR && first + k < 128; k++) {
        const uint8_t *e = w + 0x800 + (first + k) * 4;
        int ch = e[2], ext = w[0xA20 + first + k], gear = is_gear(ch), shadow = is_shadow(ch);
        if (!gear && !shadow && e[1] < 0xE0 && !(e[3] & 1) && ch < 0x20) body = 1;
        if ((!gear && !shadow) || (e[3] & 1) || e[1] >= 0xE0 || (ext & 1)) continue;
        uint8_t *g = m + SMZ_POSE_LEN + 9 + 5 * n++;
        g[0] = (uint8_t)(e[0] - lx); g[1] = (uint8_t)(e[1] - ly); g[2] = (uint8_t)ch; g[3] = e[3];
        g[4] = (uint8_t)((ext & 2) | (body ? 0x80 : 0));
    }
    m[SMZ_POSE_LEN + 8] = (uint8_t)n;
    return SMZ_POSE_LEN + 9 + 5 * n;
}

void smz_pose_in(SmzPoses *p, const uint8_t *in, int n, uint32_t now)
{
    if (n < SMZ_POSE_LEN + 1 || n > SMZ_POSE_MAX + 1 || in[0] >= 4) return;
    int s = in[0];
    const uint8_t *was = p->of[s], *m = in + 1;
    int x = rd16(m, 0), y = rd16(m, 2), dx = x - rd16(was, 0), dy = y - rd16(was, 2);
    int glide = p->at[s] && was[7] == m[7] && rd16(was, 8) == rd16(m, 8) && dx > -48 && dx < 48 && dy > -48 && dy < 48;
    p->px[s] = glide ? rd16(was, 0) : x; p->py[s] = glide ? rd16(was, 2) : y;   /* a new room or a jump: no glide */
    p->pat[s] = p->at[s];
    memcpy(p->of[s], m, (size_t)n - 1);
    p->len[s] = n - 1;
    p->at[s] = now ? now : 1;
}

void smz_pose_apply(SmzPoses *ps, uint8_t *w, size_t len, int my_seat, uint32_t now)
{
    if (len < 0x18000) return;
    int module = w[0x10], shown = (module == 0x07 || module == 0x09 || module == 0x0B) && w[0x11] == 0;
    int indoors = w[0x1B] != 0, where = indoors ? rd16(w, 0xA0) : w[0x8A], dark = (w[0xF3CA] & 0x40) != 0;
    int pick = -1;
    for (int i = 1; i <= 4 && pick < 0; i++) {   /* the next seat after last frame's that shares the room */
        int s = (ps->turn + i) & 3;
        const uint8_t *p = ps->of[s];
        if (s == my_seat || !ps->at[s] || now - ps->at[s] > SMZ_POSE_STALE_MS || !p[11] || !shown) continue;
        if (p[7] == indoors && rd16(p, 8) == where && (indoors || p[10] == dark)) pick = s;
    }
    if (pick < 0) { w[0x17700] = 0; return; }
    ps->turn = pick;
    const uint8_t *p = ps->of[pick];
    /* the messages come every SMZ_POSE_MS or so: the puppet goes from the one before to the latest over that time, one
     * message behind, instead of jumping at each */
    int span = (int)(ps->at[pick] - ps->pat[pick]), t = (int)(now - ps->at[pick]), x = rd16(p, 0), y = rd16(p, 2);
    if (span < 16) span = 16;
    if (span > 200) span = 200;
    if (t < span) { x = ps->px[pick] + (x - ps->px[pick]) * t / span; y = ps->py[pick] + (y - ps->py[pick]) * t / span; }
    wr16(w, 0x17710, x); wr16(w, 0x17712, y); w[0x17714] = p[4];
    wr16(w, 0x17716, rd16(p, 5)); w[0x17718] = (uint8_t)pick;
    /* the sword's tiles go to the follower's chars $24-$25/$34-$35, the shield's to the pushed block's $0C-$0D/$1C-$1D;
     * the shadow keeps its chars */
    int ng = ps->len[pick] >= SMZ_POSE_LEN + 9 ? p[SMZ_POSE_LEN + 8] : 0, flags = 0;
    if (ng > SMZ_POSE_GEAR || ps->len[pick] < SMZ_POSE_LEN + 9 + 5 * ng) ng = 0;
    memcpy(w + 0x17730, p + SMZ_POSE_LEN, 8);
    int order[SMZ_POSE_GEAR], nf, o = 0;   /* the entries in front of the body first */
    for (int k = 0; k < ng; k++) if (!(p[SMZ_POSE_LEN + 9 + 5 * k + 4] & 0x80)) order[o++] = k;
    nf = o;
    for (int k = 0; k < ng; k++) if (p[SMZ_POSE_LEN + 9 + 5 * k + 4] & 0x80) order[o++] = k;
    for (int k = 0; k < ng; k++) {
        const uint8_t *g = p + SMZ_POSE_LEN + 9 + 5 * order[k];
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
