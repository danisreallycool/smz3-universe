#include <string.h>
#include "smz3_coop_sm.h"
#include "smz3_state.h"
#include "sm_world.h"

#define SLOT 0xD7C0          /* the slot image in work RAM */
#define Q_BASE 0x2000        /* the receive queue in save RAM: 4-byte entries, read/write pointers, init marker */
#define Q_READ 0x2600
#define Q_WRITE 0x2602
#define Q_MARK 0x26FE
#define Q_SHADOW 0x3200      /* the location of each entry, ours (S4 §1.4) */
#define Q_MAX 384
#define PLM_IDS 0x1C37
#define PLM_ARGS 0x1DC7
#define PLM_SLOTS 40

static int rd16(const uint8_t *p, int a) { return p[a] | p[a + 1] << 8; }
static void wr16(uint8_t *p, int a, int v) { p[a] = (uint8_t)v; p[a + 1] = (uint8_t)(v >> 8); }

int smz_coop_sm_or_mask(int o)
{
    if (o == 0x60) return 0xC1;                 /* Zebes awake, Phantoon's and Ridley's statues */
    if (o == 0x61) return 0x3F;                 /* the other statues, Tourian's entrance, tube, acid, Shaktool */
    if (o >= 0x68 && o <= 0x6C) return 0x07;    /* bosses, mini-bosses, torizos of Crateria to Maridia */
    if (o >= 0xF0 && o < 0x130) return 0xFF;    /* doors */
    if (o >= 0x148 && o < 0x150) return 0xFF;   /* map stations */
    if (smz3_sm_alone()) return 0;
    if (o == 0x70 || o == 0x71 || o == 0x74 || o == 0x75) return 0xFF;   /* SMZ3: keycards, map markers */
    if (o == 0x72) return 0x0F;                 /* SMZ3: boss tokens */
    return 0;
}

int smz_coop_sm_loc_flag(int j, int *bit)
{
    const smz3_location *l = &smz3_locations[j];
    if (l->game != SMZ3_GAME_METROID) return -1;
    *bit = (int)l->flag;
    return 0xB0 + (int)l->addr;
}

/* The location id the base patch and its item PLMs use: the bit number in $7ED870 */
static int loc_id(int j)
{
    const smz3_location *l = &smz3_locations[j];
    int id = (int)l->addr * 8;
    for (unsigned f = l->flag; f > 1; f >>= 1) id++;
    return id;
}

int smz_coop_sm_item(const SmzCoop *c, int j)
{
    if (smz3_locations[j].game != SMZ3_GAME_METROID || !c->rom) return -1;
    int idx = sm_loc_index(loc_id(j));
    if (idx < 0 || SM_LOCS[idx].addr + 1 >= c->rom_len) return -1;
    int plm = rd16(c->rom, (int)SM_LOCS[idx].addr);
    static const int BASES[] = {0xEED7, 0xEF2B, 0xEF7F};   /* visible, chozo, hidden: 21 items each, 4 bytes apart */
    for (int b = 0; b < 3; b++)
        if (plm >= BASES[b] && plm < BASES[b] + 21 * 4 && (plm - BASES[b]) % 4 == 0) return (plm - BASES[b]) / 4;
    return -1;
}

const char *smz_coop_sm_item_name(int item)
{
    static const char *const N[21] = {"Energy Tank", "Missile", "Super Missile", "Power Bomb", "Bombs", "Charge Beam",
        "Ice Beam", "Hi-Jump Boots", "Speed Booster", "Wave Beam", "Spazer", "Spring Ball", "Varia Suit", "Gravity Suit",
        "X-Ray Scope", "Plasma Beam", "Grappling Beam", "Space Jump", "Screw Attack", "Morphing Ball", "Reserve Tank"};
    return item >= 0 && item < 21 ? N[item] : "an item";
}

int smz_coop_sm_safe(const uint8_t *w) { return rd16(w, 0x0998) == 8; }

int smz_coop_sm_plm_live(const uint8_t *w, int id)
{
    for (int i = 0; i < PLM_SLOTS; i++) {
        int plm = rd16(w, PLM_IDS + 2 * i);
        if (plm >= 0xEED7 && plm <= 0xEFE8 && rd16(w, PLM_ARGS + 2 * i) == id) return 1;
    }
    return 0;
}

static int in_boss_room(const uint8_t *w)
{
    static const int ROOMS[] = {0x9804, 0x9DC7, 0xA59F, 0xA98D, 0xB283, 0xB32E, 0xCD13, 0xD95E, 0xDA60};
    int r = rd16(w, 0x079B);
    for (unsigned i = 0; i < sizeof ROOMS / sizeof ROOMS[0]; i++) if (ROOMS[i] == r) return 1;
    return 0;
}

static int queue_ready(const SmzCoop *c)
{
    return c->sram && c->sram_len >= Q_SHADOW + Q_MAX && rd16(c->sram, Q_MARK) == 0xCAFE;
}

/* Location id already has an entry in the queue (given, or to be given again after a reload) */
static int queued(const SmzCoop *c, int id, int wptr)
{
    for (int k = 0; k < wptr && k < Q_MAX; k++) if (c->sram[Q_SHADOW + k] == id) return 1;
    return 0;
}

static void push(SmzCoop *c, int kind, int a, int b)
{
    if (c->nout < SMZ_COOP_OUT) c->out[c->nout++] = (SmzCoopEvent){kind, a, b, ""};
}

void smz_coop_sm_scan(SmzCoop *c, const uint8_t *w, const SmzTracker *t)
{
    for (unsigned j = 0; j < smz3_location_count && j < SMZ_TRK_MAX_LOCS; j++)
        if (t->cleared[j] && !c->known[j] && (smz3_locations[j].game == SMZ3_GAME_METROID || c->smz3)) { c->known[j] = 1; push(c, SMZ_COOP_LOC, (int)j, 0); }
    for (int o = 0; o < SMZ_COOP_SM_BLOCK && c->nout < SMZ_COOP_OUT - 16; o++) {
        int m = smz_coop_sm_or_mask(o);
        if (!m) continue;
        int v = w[SLOT + o] & m, fresh = v & ~c->sm_base[o];
        if (!fresh) continue;
        c->sm_base[o] |= (uint8_t)v;
        if (fresh & ~c->sm_room[o]) push(c, SMZ_COOP_MFLAG, o, fresh & ~c->sm_room[o]);
    }
}

void smz_coop_sm_apply_flags(SmzCoop *c, uint8_t *w)
{
    int boss = in_boss_room(w), area = w[0x079F];
    for (int o = 0; o < SMZ_COOP_SM_BLOCK; o++) {
        int want = c->sm_room[o] & smz_coop_sm_or_mask(o) & ~w[SLOT + o];
        if (!want || (boss && o >= 0x68 && o <= 0x6C)) continue;
        w[SLOT + o] |= (uint8_t)want;
        c->sm_base[o] |= (uint8_t)want;
        if (o == 0x148 + area) w[0x0789] = 1;   /* the pause map of the area the player is in */
    }
    for (int b = 0; b < 0x40; b++) {   /* SMZ3: locations whose items the ROM gave, unless the item still lies here */
        int want = c->sm_locs[b] & ~w[SLOT + 0xB0 + b];
        for (int i = 0; want && i < 8; i++)
            if ((want >> i & 1) && !smz_coop_sm_plm_live(w, b * 8 + i)) w[SLOT + 0xB0 + b] |= (uint8_t)(1 << i);
    }
}

void smz_coop_sm_apply(SmzCoop *c, uint8_t *w)
{
    smz_coop_sm_apply_flags(c, w);
    if (!queue_ready(c)) return;
    int rptr = rd16(c->sram, Q_READ), wptr = rd16(c->sram, Q_WRITE);
    /* the ROM has given these: their location bits now, unless the item still lies in this room */
    for (int k = 0; k < rptr && k < Q_MAX; k++) {
        int id = c->sram[Q_SHADOW + k];
        if (id == 0xFF || smz_coop_sm_plm_live(w, id)) continue;
        int o = 0xB0 + id / 8, bit = 1 << (id % 8);
        w[SLOT + o] |= (uint8_t)bit;
    }
    for (int i = 0; i < c->ngive;) {
        int j = c->give_loc[i], bit, o = smz_coop_sm_loc_flag(j, &bit), id = loc_id(j);
        int drop = o < 0 || (w[SLOT + o] & bit) || queued(c, id, wptr);
        if (!drop && smz_coop_sm_plm_live(w, id)) { i++; continue; }   /* the player may still take it here */
        if (!drop) {
            if (wptr >= Q_MAX) return;
            wr16(c->sram, Q_BASE + 4 * wptr, c->give_seat[i] + 1);
            wr16(c->sram, Q_BASE + 4 * wptr + 2, c->give[i]);
            c->sram[Q_SHADOW + wptr] = (uint8_t)id;
            wr16(c->sram, Q_WRITE, ++wptr);
        }
        c->ngive--;
        memmove(c->give + i, c->give + i + 1, sizeof c->give[0] * (size_t)(c->ngive - i));
        memmove(c->give_loc + i, c->give_loc + i + 1, sizeof c->give_loc[0] * (size_t)(c->ngive - i));
        memmove(c->give_seat + i, c->give_seat + i + 1, sizeof c->give_seat[0] * (size_t)(c->ngive - i));
    }
}

void smz_coop_sm_where(const uint8_t *w, int out[5])
{
    out[0] = 2;
    out[1] = w[0x079F];
    out[2] = rd16(w, 0x079B);
    out[3] = rd16(w, 0x0AF6);
    out[4] = rd16(w, 0x0AFA);
}
