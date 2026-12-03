#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "smz3_coop.h"
#include "smz3_coop_draw.h"
#include "smz3_coop_pose.h"
#include "smz3_coop_sm.h"
#include "smz3_coop_smz3.h"
#include "smz3_coop_zones.h"
#include "smz3_json.h"
#include "smz3_state.h"
#include "z3_world_gen.h"

/* The ALttP save block in work RAM and the bytes around it (S2 §1, §3) */
#define SAVE 0xF000
#define GIVE_ITEM 0x17740  /* $7F7740/41: the item and the request z3_rom_coop_hooks gives once Link is free */
#define GIVE_ASK 0x17741
#define GIVE_BIT 0x17742   /* $7F7742/44: the location's bit and where, when the ROM marks it taken as it gives (GiveMark): */
#define GIVE_ROOM 0x17744  /* a $0402 bit of the room the player stands in, or an overworld area's bit ($8000 + area) */
#define LIVE_ROOM 0x17780  /* $7F7780-86: that room's shared chests and doors, opened in front of the player (live_open.asm) */
#define LIVE_CHESTS 0x17782
#define LIVE_DOORS 0x17784
#define LIVE_NEXT 0x17786  /* 1: a neighbour's doors changed */
#define LIVE_UNDONE 0x17788 /* door bits of this room the ROM has no way to open */
#define OW_STEP 0x1778A    /* an area event drawn live: 1 overlay asked, 2 done, 3 cells listed (live_open.asm) */
#define OW_AREA 0x1778B
#define OW_COUNT 0x1778C
#define OW_NEXT 0x1778E
#define OW_CELLS 0x17800   /* up to OW_MAX words: byte positions in the map16 tilemap */
#define OW_MAX 0x150   /* cells within 16 px of the screen: at most 19 x 17 with the camera off the 16 px grid */
#define MAP16 0x2000       /* the map16 tilemap ($7E2000), 64 x 64 cells */
#define SETTLE_FRAMES 10
#define TICK_FRAMES 30

/* The bits of save byte o shared with OR (0: not shared this way). Rooms: doors, keys, chests; the quadrant bits and the
 * water state (reset on purpose by the floodgate fix) stay each player's own. */
static int or_mask(int o)
{
    if (o < 0x250) {
        int m = o & 1 ? 0xFF : 0xF0;
        if (o == 0x10B * 2 || o == 0x37 * 2 || o == 0x35 * 2) m &= ~0x80;
        if (o == 0x28 * 2 + 1) m &= ~0x01;
        return m;
    }
    if (o >= 0x280 && o < 0x340) return o == 0x2BB || o == 0x2FB ? 0xDF : 0xFF;
    switch (o) {
    case 0x364: case 0x365: case 0x366: case 0x367: case 0x368: case 0x369:   /* compasses, big keys, maps */
    case 0x374: case 0x379: case 0x37A:                                       /* pendants, abilities, crystals */
    case 0x38C: case 0x38E: case 0x38F:                                       /* inventory and bow tracking */
    case 0x3C6: case 0x3C9: case 0x40F: case 0x410: case 0x411: case 0x414: case 0x415: case 0x472: case 0x473:
        return 0xFF;
    case 0x38D: return 0x02;
    case 0x416: return 0x01;
    }
    return 0;
}

static void push(SmzCoop *c, int kind, int a, int b, const char *cause)
{
    if (c->nout >= SMZ_COOP_OUT) return;
    SmzCoopEvent *e = &c->out[c->nout++];
    e->kind = kind; e->a = a; e->b = b;
    snprintf(e->cause, sizeof e->cause, "%s", cause ? cause : "");
}

void smz_coop_reset(SmzCoop *c, int seat, int rupees_shared, const uint8_t *rom, size_t rom_len)
{
    memset(c, 0, sizeof *c);
    c->on = 1;
    c->seat = seat;
    c->rupees_shared = rupees_shared;
    c->rom = rom;
    c->rom_len = rom_len;
    c->noticed_where = -1;
    c->my_label = 1;
}

void smz_coop_set_sram(SmzCoop *c, uint8_t *sram, size_t len) { c->sram = sram; c->sram_len = len; }   /* hosts may call it every frame */

static int where_game;   /* SMZ3: the game the last frame saw running, for smz_coop_where */

/* A location's flag in the save block, as the tracker reads it */
int smz_coop_z3_loc_flag(int j, int *bit)
{
    const smz3_location *l = &smz3_locations[j];
    if (l->game != SMZ3_GAME_ZELDA) return -1;
    if (l->zelda_misc) { *bit = l->flag; return 0x280 + (int)l->addr; }
    *bit = 1 << (l->flag & 7);
    return (int)l->addr * 2 + (l->flag >= 8);
}

/* The bits of offset o that are a location's own: they travel with its check, never as a flag, so the item is given
 * before the save shows the location done */
static int loc_bits(int o)
{
    static uint8_t mask[SMZ_COOP_BLOCK];
    static int ready;
    if (!ready) {
        for (unsigned j = 0; j < smz3_location_count; j++) {
            int bit, at = smz_coop_z3_loc_flag((int)j, &bit);
            if (at >= 0 && at < SMZ_COOP_BLOCK) mask[at] |= (uint8_t)bit;
        }
        ready = 1;
    }
    return o >= 0 && o < SMZ_COOP_BLOCK ? mask[o] : 0;
}

/* The item a partner's check gives here: dungeon items become the ones of that dungeon, small keys come with the counts */
static int item_for(const SmzCoop *c, int j)
{
    if ((unsigned)j >= smz_coop_z3_map_count) return -1;
    int32_t at = smz_coop_z3_item_addr[j];
    int d = smz_coop_z3_dungeon[j];
    if (at < 0 || !c->rom || (size_t)at >= c->rom_len) return -1;
    int item = c->rom[at];
    if (item == 0x24 || (item >= 0xA0 && item <= 0xAF)) return -1;
    if (d >= 0 && item == 0x25) return 0x8F - d;
    if (d >= 0 && item == 0x32) return 0x9F - d;
    if (d >= 0 && item == 0x33) return 0x7F - d;
    return item;
}

static const char *item_name(int item)
{
    static char name[48];
    name[0] = 0;
    for (int i = 0; i < Z3_ITEM_COUNT; i++) if (Z3_ITEMS[i].byte == item) {
        const char *s = Z3_ITEMS[i].name;   /* CamelCase into words */
        size_t n = 0;
        for (; *s && n + 2 < sizeof name; s++) {
            if (n && *s >= 'A' && *s <= 'Z' && name[n - 1] != ' ') name[n++] = ' ';
            name[n++] = *s;
        }
        name[n] = 0;
        break;
    }
    return name[0] ? name : "an item";
}

int smz_coop_players(const SmzCoop *c, char *out, size_t cap)
{
    size_t n = 0;
    int count = 0;
    if (cap) out[0] = 0;
    for (int s = 0; s < 4 && cap; s++) {
        if (!c->in_room[s] && s != c->seat) continue;
        char one[24];
        if (c->names[s][0]) snprintf(one, sizeof one, "%s", c->names[s]);
        else snprintf(one, sizeof one, "Player %d", s + 1);
        const char *tn = c->sm || c->smz3 ? NULL : smz_tunic_name(s == c->seat ? c->my_tunic : c->tunic[s]), *st = s == c->seat ? "you" : c->away[s] ? "away" : NULL;
        char tag[32] = "";
        if (st || tn) snprintf(tag, sizeof tag, " (%s%s%s)", st ? st : "", st && tn ? ", " : "", tn ? tn : "");
        int k = snprintf(out + n, cap - n, "%s%s%s", count ? ", " : "", one, tag);
        if (k < 0 || (size_t)k >= cap - n) break;
        n += (size_t)k;
        count++;
    }
    return count;
}

/* The name of where smz_coop_where's numbers put a player; ow is their overworld spot when indoors (x, y, dark + 1). */
static void zone_name(const int w[5], const int ow[3], char *out, size_t cap)
{
    static const char *const SM_AREAS[] = {"Crateria", "Brinstar", "Norfair", "Wrecked Ship", "Maridia", "Tourian", "Ceres Station"};
    static const char *const DUNGEONS[] = {"Hyrule Castle", "Hyrule Castle", "Eastern Palace", "Desert Palace", "Castle Tower",
        "Swamp Palace", "Palace of Darkness", "Misery Mire", "Skull Woods", "Ice Palace", "Tower of Hera", "Thieves' Town",
        "Turtle Rock", "Ganon's Tower"};
    out[0] = 0;
    if (w[0] == 2) { if (w[1] >= 0 && w[1] < 7) snprintf(out, cap, "%s", SM_AREAS[w[1]]); return; }
    if (w[0] != 1) return;
    int dark = w[1] & 1, in = w[1] >> 1 & 1, d = ((w[1] >> 2) - 1) & 0xFF, x = w[3], y = w[4];   /* d: $040C, 0xFF none */
    if (in && d < 0x1C && !(d & 1)) { snprintf(out, cap, "%s", DUNGEONS[d / 2]); return; }
    if (in) {
        if (ow[2]) { x = ow[0]; y = ow[1]; dark = ow[2] - 1; }
        else if (w[2] == 0x104 || w[2] == 0x12) { x = w[2] == 0x104 ? 0x08B8 : 0x0758; y = w[2] == 0x104 ? 0x0AE8 : 0x0430; dark = 0; }   /* where a game starts */
        else { snprintf(out, cap, "Inside"); return; }
    } else if (w[2] >= 0x80) {
        if (w[2] <= 0x81) snprintf(out, cap, "%s", SMZ_OW_NAMES[w[2]]);
        return;
    } else dark = w[2] >> 6 & 1;   /* the area loaded ($8A) says the world, also when the save's world flag lags */
    const char *n = SMZ_OW_NAMES[((y >> 9) & 7) * 8 + ((x >> 9) & 7) + (dark ? 0x40 : 0)];   /* 512-pixel screens */
    snprintf(out, cap, in ? "%s (inside)" : "%s", n);
}

int smz_coop_rows(const SmzCoop *c, const int my_where[5], const SmzPoses *poses, SmzCoopRow out[4])
{
    int n = 0;
    for (int s = 0; c->on && s < 4; s++) {
        int me = s == c->seat;
        if (!c->in_room[s] && !me) continue;
        SmzCoopRow *r = &out[n++];
        r->seat = s;
        r->me = me;
        r->away = !me && c->away[s];
        r->tunic = c->sm || c->smz3 ? 0 : me ? c->my_tunic : c->tunic[s];
        if (c->names[s][0]) snprintf(r->name, sizeof r->name, "%s", c->names[s]);
        else snprintf(r->name, sizeof r->name, "Player %d", s + 1);
        static const int none[5];
        int ow[3] = {c->ow_spot[s][0], c->ow_spot[s][1], c->ow_spot[s][2]};
        const uint8_t *p = poses && poses->at[s] && poses->len[s] > SMZ_POSE_EXIT_DARK ? poses->of[s] : NULL;
        if (p && p[SMZ_POSE_INDOORS] && (p[SMZ_POSE_EXIT_X] | p[SMZ_POSE_EXIT_X + 1] | p[SMZ_POSE_EXIT_Y] | p[SMZ_POSE_EXIT_Y + 1])) {
            ow[0] = p[SMZ_POSE_EXIT_X] | p[SMZ_POSE_EXIT_X + 1] << 8;   /* the door they went in by */
            ow[1] = p[SMZ_POSE_EXIT_Y] | p[SMZ_POSE_EXIT_Y + 1] << 8;
            ow[2] = p[SMZ_POSE_EXIT_DARK] + 1;
        }
        zone_name(me ? my_where : c->where_on[s] ? c->where[s] : none, me ? c->my_ow : ow, r->zone, sizeof r->zone);
    }
    return n;
}

/* The tracker's picture of an ALttP item (its inventory icon name, as smz3_inventory_items has them), NULL for none */
const char *smz_coop_z3_item_icon(int item)
{
    static const struct { uint8_t from, to; const char *icon; } PICS[] = {
        {0x00, 0x03, "sword.png"}, {0x49, 0x49, "sword.png"}, {0x50, 0x50, "sword.png"}, {0x5E, 0x5E, "sword.png"},
        {0x04, 0x06, "shield.png"}, {0x5F, 0x5F, "shield.png"}, {0x22, 0x23, "mail.png"}, {0x60, 0x60, "mail.png"},
        {0x1B, 0x1C, "gloves.png"}, {0x61, 0x61, "gloves.png"}, {0x0B, 0x0B, "bow.png"}, {0x3A, 0x3B, "bow.png"},
        {0x64, 0x65, "bow.png"}, {0x58, 0x58, "silver arrows.png"}, {0x0C, 0x0C, "blue boomerang.png"},
        {0x2A, 0x2A, "red boomerang.png"}, {0x0A, 0x0A, "hookshot.png"}, {0x07, 0x07, "fire rod.png"},
        {0x08, 0x08, "ice rod.png"}, {0x0F, 0x0F, "bombos.png"}, {0x10, 0x10, "ether.png"}, {0x11, 0x11, "quake.png"},
        {0x12, 0x12, "lamp.png"}, {0x09, 0x09, "hammer.png"}, {0x21, 0x21, "bug catching net.png"},
        {0x1D, 0x1D, "book of mudora.png"}, {0x15, 0x15, "cane of somaria.png"}, {0x18, 0x18, "cane of byrna.png"},
        {0x19, 0x19, "magic cape.png"}, {0x1A, 0x1A, "magic mirror.png"}, {0x4B, 0x4B, "pegasus boots.png"},
        {0x1E, 0x1E, "zora's flippers.png"}, {0x1F, 0x1F, "moon pearl.png"}, {0x0D, 0x0D, "magic powder.png"},
        {0x29, 0x29, "mushroom.png"}, {0x13, 0x13, "shovel.png"}, {0x14, 0x14, "flute.png"}, {0x4A, 0x4A, "flute.png"},
        {0x16, 0x16, "bottle.png"}, {0x2B, 0x2D, "bottle.png"}, {0x3C, 0x3D, "bottle.png"}, {0x48, 0x48, "bottle.png"},
        {0x4E, 0x4F, "half magic.png"}, {0x3E, 0x3F, "heart container.png"}, {0x17, 0x17, "heart piece.png"},
    };
    for (size_t i = 0; i < sizeof PICS / sizeof PICS[0]; i++) if (item >= PICS[i].from && item <= PICS[i].to) return PICS[i].icon;
    return NULL;
}

static int in_dungeon(const uint8_t *w) { return w[0x040C] != 0xFF ? w[0x040C] / 2 : -1; }

/* The small keys of dungeon i as the player has them now: the live count inside it, else the stored one */
static int keys_of(const uint8_t *w, int i)
{
    if (i == 14) return w[SAVE + 0x38B];
    int d = in_dungeon(w);
    return d == i || (i == 1 && d == 0) ? w[SAVE + 0x36F] : w[SAVE + 0x37C + i];
}

static int safe_now(const uint8_t *w)
{
    int s = w[0x5D];
    return (w[0x10] == 0x07 || w[0x10] == 0x09) && w[0x11] == 0 && !w[0x02E4] && !w[0x03EF] && !w[0x0112]
        && (s == 0x00 || s == 0x04 || s == 0x11 || s == 0x17);
}

static int get16(const uint8_t *w, int at) { return w[at] | w[at + 1] << 8; }

/* Every frame in a room: the bits it marks as they are set ($0402: chests and keys from pots and enemies; $0400: doors), so
 * a small key taken or spent goes out with the room and bits as its cause and the server counts a key two players took or
 * spent at once only once. While a room's bits wait for the scan, another room's are not kept. */
static void key_bits(SmzCoop *c, const uint8_t *w)
{
    if (w[0x10] != 0x07 || !w[0x1B]) return;
    int room = get16(w, 0xA0), b402 = get16(w, 0x402), b400 = get16(w, 0x400);
    if (room != c->key_room_at) {
        if (!c->key_got_bits && !c->key_spent_bits) c->key_room_at = room;
    } else if (w[0x11] == 0 || w[0x11] == 4) {   /* play or a door unlocking; in a room change they are the next room's */
        c->key_got_bits |= b402 & ~c->key_prev402;
        c->key_spent_bits |= b400 & ~c->key_prev400;
    }
    c->key_prev402 = b402;
    c->key_prev400 = b400;
}

/* Link's death, once as the game over module starts (a fairy in a bottle may still bring him back there) */
static void death(SmzCoop *c, const uint8_t *w)
{
    int dead = w[0x10] == 0x12;
    if (dead && !c->dead) push(c, SMZ_COOP_DIE, 0, 0, NULL);
    c->dead = dead;
}

/* What changed here since the last tick, as events */
static void scan(SmzCoop *c, const uint8_t *w, const SmzTracker *t)
{
    for (unsigned j = 0; j < smz3_location_count && j < SMZ_TRK_MAX_LOCS; j++)
        if (t->cleared[j] && !c->known[j] && (smz3_locations[j].game == SMZ3_GAME_ZELDA || c->smz3)) { c->known[j] = 1; push(c, SMZ_COOP_LOC, (int)j, 0, NULL); }
    /* ALttP alone: the room the player stands in is saved only as it leaves; its live copies go out now, so a partner
     * there sees a door or chest open in front of it */
    int here = !c->smz3 && !c->sm && w[0x10] == 0x07 && w[0x11] == 0 && w[0x1B] ? get16(w, 0xA0) : -1, live = 0;
    if (here >= 0 && here < 0x128) live = get16(w, 0x402) >> 4 | (get16(w, 0x400) & 0xF000);
    else here = -1;
    if (here >= 0)   /* a chest opened here is a check now, not when the player walks out */
        for (unsigned j = 0; j < smz3_location_count && j < SMZ_TRK_MAX_LOCS; j++) {
            int bit, at = smz_coop_z3_loc_flag((int)j, &bit);
            if (at >= 0 && at / 2 == here && !c->known[j] && (live >> (at & 1) * 8 & bit)) { c->known[j] = 1; push(c, SMZ_COOP_LOC, (int)j, 0, NULL); }
        }
    for (int o = 0; o < SMZ_COOP_BLOCK && c->nout < SMZ_COOP_OUT - 16; o++) {
        int m = or_mask(o);
        if (!m) continue;
        int v = (w[SAVE + o] | (o / 2 == here ? live >> (o & 1) * 8 & 0xFF : 0)) & m, fresh = v & ~c->base[o];
        if (!fresh) continue;
        c->base[o] |= (uint8_t)v;
        if (fresh & ~c->room[o]) push(c, SMZ_COOP_FLAG, o, fresh & ~c->room[o], NULL);
    }
    /* a door unlocking ($11 = 4) takes the key frames before it sets its bit: the key waits for the bit, its cause */
    for (int i = 1; i < SMZ_COOP_KEYS && !(w[0x10] == 0x07 && w[0x11] == 4); i++) {   /* 0, the sewers, goes with 1 */
        int k = keys_of(w, i);
        if (!c->have_keys) { c->key_base[i] = k; continue; }
        char cause[24];
        for (int n = 0; k > c->key_base[i]; c->key_base[i]++, n++) {
            if (c->key_got_bits) snprintf(cause, sizeof cause, "g%X.%X.%d", c->key_room_at, c->key_got_bits, n);
            push(c, SMZ_COOP_KEY, i, 1, c->key_got_bits ? cause : NULL);
        }
        for (int n = 0; k < c->key_base[i]; c->key_base[i]--, n++) {
            int bits = c->key_spent_bits ? c->key_spent_bits : c->key_got_bits << 16;   /* a key block marks $0402 */
            if (bits) snprintf(cause, sizeof cause, "s%X.%X.%d", c->key_room_at, bits, n);
            push(c, SMZ_COOP_KEY, i, -1, bits ? cause : NULL);
        }
    }
    if (!(w[0x10] == 0x07 && w[0x11] == 4)) {
        c->have_keys = 1;
        c->key_got_bits = c->key_spent_bits = 0;
    }
    int rup = w[SAVE + 0x360] | w[SAVE + 0x361] << 8;
    if (c->have_rup && c->rupees_shared && rup != c->rup_base) push(c, SMZ_COOP_RUP, rup - c->rup_base, 0, NULL);
    c->rup_base = rup;
    c->have_rup = 1;
}

static void put16(uint8_t *w, int at, int v) { w[at] = (uint8_t)v; w[at + 1] = (uint8_t)(v >> 8); }

/* A line for the player when a partner's change cannot be drawn where the player stands; once per change there */
static void notice_here(SmzCoop *c, int where, int bits)
{
    if (where != c->noticed_where) { c->noticed_where = where; c->noticed_bits = 0; }
    bits &= ~c->noticed_bits;
    if (!bits) return;
    c->noticed_bits |= bits;
    snprintf(c->notice, sizeof c->notice, "Opened by a partner: re-enter if you don't see it");
    c->notice_icon = NULL;
    c->notice_seq++;
}

/* A boss's heart container lying in the room (sprite EA, sprite_A set): until then that bit would end the fight */
static int boss_heart_lying(const uint8_t *w)
{
    for (int k = 0; k < 16; k++) if (w[0x0DD0 + k] && w[0x0E20 + k] == 0xEA && w[0x0D90 + k]) return 1;
    return 0;
}

/* The others' progress into RAM, at the safe moment only */
static void apply(SmzCoop *c, uint8_t *w)
{
    int here = w[0x1B] ? get16(w, 0xA0) : -1;   /* the room the player stands in: its word is the game's until it leaves */
    int live = !c->smz3 && w[0x10] == 0x07 && here >= 0 && here < 0x128;   /* ALttP alone: its chests and doors open live */
    /* an area item the ROM has yet to give (Link swimming, say): its bit is GiveMark's to set, or nothing would be given */
    int asked = w[GIVE_ASK] && (get16(w, GIVE_ROOM) & 0x8000) ? 0x280 + (get16(w, GIVE_ROOM) & 0xFF) : -1;
    for (int o = 0; o < SMZ_COOP_BLOCK; o++) {
        int want = c->room[o] & or_mask(o) & ~w[SAVE + o] & (o == asked ? ~get16(w, GIVE_BIT) : 0xFF);
        if (!want || (o < 0x250 && o / 2 == here)) continue;
        w[SAVE + o] |= (uint8_t)want;
        c->base[o] |= (uint8_t)want;
        if (!c->smz3 && o - 0x280 == w[0x8A] && w[0x10] == 0x09 && w[0x8A] < 0x80 && (want & 0x20) && !w[OW_STEP]) {
            memcpy(c->ow_snap, w + MAP16, sizeof c->ow_snap);   /* the area's event: its overlay drawn live (ow_cells) */
            w[OW_AREA] = w[0x8A];
            w[OW_STEP] = 1;
        }
        /* an area bit with no live path (the randomizer's Agahnim barrier, 0x1B bit 6): a notice while the player is there */
        if (!c->smz3 && o - 0x280 == w[0x8A] && w[0x10] == 0x09 && w[0x8A] < 0x80 && (want & ~0x22 & ~loc_bits(o)))
            notice_here(c, 0x1000 | w[0x8A], want & ~0x22 & ~loc_bits(o));
        int d = o / 2 - here;   /* a neighbour's door may open one of this room's from the other side */
        if (live && o < 0x250 && (o & 1) && (want & 0xF0) && (d == 1 || d == -1 || d == 16 || d == -16)) w[LIVE_NEXT] = 1;
    }
    for (int i = 0; i < SMZ_COOP_KEYS; i++) {
        if (!c->key_new[i]) continue;
        int k = c->key_room[i] > 99 ? 99 : c->key_room[i];
        c->key_new[i] = 0;
        if (i == 14) w[SAVE + 0x38B] = (uint8_t)k;
        else {
            w[SAVE + 0x37C + i] = (uint8_t)k;
            if (i <= 1) w[SAVE + 0x37C + (i ^ 1)] = (uint8_t)k;   /* sewers and Hyrule Castle are one counter */
            int d = in_dungeon(w);
            if (d == i || (i <= 1 && d >= 0 && d <= 1)) w[SAVE + 0x36F] = (uint8_t)k;
        }
        c->key_base[i] = k;
    }
    if (c->rup_in) {
        int r = (w[SAVE + 0x360] | w[SAVE + 0x361] << 8) + c->rup_in;
        r = r < 0 ? 0 : r > 999 ? 999 : r;
        w[SAVE + 0x360] = (uint8_t)r; w[SAVE + 0x361] = (uint8_t)(r >> 8);
        c->rup_base = r;
        c->rup_in = 0;
    }
    /* one item at a time; the next waits for a new settle. A location whose flag the save already has (back in the room
     * after a restart, or opened here while it waited) gives nothing. SMZ3 gives through the combo's queue instead.
     * A location of the room the player stands in gives now: the ROM gives the item only if the player has not taken it,
     * and marks it taken in the same frame (GiveMark: the chest opens, an item lying there goes away). A boss's heart
     * container waits until it lies there (its bit before that would end the fight), else for the player to leave. An
     * overworld area's item goes the same way: its sprite goes if the player stands in that area. */
    int bit, o = c->ngive ? smz_coop_z3_loc_flag(c->give_loc[0], &bit) : -1;
    int in_room = o >= 0 && o < 0x250 && o / 2 == here, m = in_room ? bit << (o & 1 ? 12 : 4) : 0;
    int mark = in_room && live && ((m & 0x7F00) || (m == 0x8000 && boss_heart_lying(w)));
    int area = o >= 0x280 && o < 0x280 + 0x82 ? o - 0x280 : -1;
    if (!c->smz3 && c->ngive && w[GIVE_ASK] == 0 && (!in_room || mark)) {
        int has = (o >= 0 && o < SMZ_COOP_BLOCK && (w[SAVE + o] & bit)) || (mark && (get16(w, 0x402) & m));
        if (!has) {
            put16(w, GIVE_BIT, mark ? m : area >= 0 ? bit : 0);
            put16(w, GIVE_ROOM, mark ? here : area >= 0 ? 0x8000 | area : 0);
            w[GIVE_ITEM] = (uint8_t)c->give[0];
            w[GIVE_ASK] = 1;
        }
        if (o >= 0 && o < SMZ_COOP_BLOCK) c->room[o] |= (uint8_t)bit;
        c->ngive--;
        memmove(c->give, c->give + 1, sizeof c->give[0] * (size_t)c->ngive);
        memmove(c->give_loc, c->give_loc + 1, sizeof c->give_loc[0] * (size_t)c->ngive);
        memmove(c->give_seat, c->give_seat + 1, sizeof c->give_seat[0] * (size_t)c->ngive);
        c->settle = 0;
    }
    if (live) {   /* the chest of an item not given yet stays shut until the ROM gives it */
        int word = (c->room[here * 2] & or_mask(here * 2)) | (c->room[here * 2 + 1] & or_mask(here * 2 + 1)) << 8;
        int hold = w[GIVE_ASK] && get16(w, GIVE_ROOM) == here ? get16(w, GIVE_BIT) : 0;
        put16(w, LIVE_ROOM, here);
        put16(w, LIVE_CHESTS, (word & 0x3F0) << 4 & ~hold);
        put16(w, LIVE_DOORS, word & 0xF000);
        /* what the ROM does not draw: the room's events (save bits 4-11 past its chests that are no location's: water,
         * moving walls, torches, a bombed floor) and the doors it has no way to open (shutters and the like) */
        int chests = ((1 << (w[0x498] / 2)) - 1) << 4, locs = loc_bits(here * 2) | loc_bits(here * 2 + 1) << 8;
        int events = word & 0x0FF0 & ~(get16(w, 0x402) >> 4) & ~chests & ~locs;
        int doors = get16(w, LIVE_UNDONE) & word & ~get16(w, 0x400);
        put16(w, LIVE_UNDONE, 0);
        if (events | doors) notice_here(c, here, events | doors);
    }
}

#define MAP_HEADS 0x17AA0   /* $7F7AA0: the partners on the game's own world map (map_partners.asm) */

/* The partners for the game's world map, every frame: their last place outdoors (the door they went in by while indoors),
 * in the world the map shows, Link's map head in their seat's colour */
static void map_heads(SmzCoop *c, uint8_t *w)
{
    static const uint8_t COLOUR[4] = {0x30 | 4 << 1, 0x30 | 5 << 1, 0x30 | 3 << 1, 0x30 | 1 << 1};   /* OAM palettes 4, 5, 3, 1: none looks like Link (7) */
    for (int s = 0; s < 4; s++) {
        const int *v = c->where[s];
        if (c->where_on[s] && v[0] == 1 && !(v[1] & 2) && v[2] < 0x80) { c->ow_spot[s][0] = v[3]; c->ow_spot[s][1] = v[4]; c->ow_spot[s][2] = (v[1] & 1) + 1; }
        else if (c->where_on[s] && v[0] == 1 && (v[1] & 2) && !c->ow_spot[s][2] && (v[2] == 0x104 || v[2] == 0x12)) {
            /* not outdoors yet: a game starts in Link's house or the sanctuary, so the head waits at its door */
            c->ow_spot[s][0] = v[2] == 0x104 ? 0x08B8 : 0x0758;
            c->ow_spot[s][1] = v[2] == 0x104 ? 0x0AE8 : 0x0430;
            c->ow_spot[s][2] = 1;
        }
    }
    int dark = (w[0x8A] & 0x40) != 0, n = 0;
    for (int s = 0; s < 4 && n < 3; s++) {
        if (s == c->seat || !c->where_on[s] || !c->ow_spot[s][2] || c->ow_spot[s][2] - 1 != dark) continue;
        uint8_t *e = w + MAP_HEADS + 2 + 6 * n++;
        put16(e, 0, c->ow_spot[s][0]);
        put16(e, 2, c->ow_spot[s][1]);
        e[4] = COLOUR[s];
    }
    w[MAP_HEADS] = (uint8_t)n;
}

/* An area event's overlay, step 2: the map16 cells it changed, those on screen (or near) for the ROM to draw; the rest
 * come in from the tilemap as the screen scrolls to them */
static void ow_cells(SmzCoop *c, uint8_t *w)
{
    if (w[OW_STEP] != 2) return;
    if (w[0x10] != 0x09 || w[0x8A] != w[OW_AREA]) { w[OW_STEP] = 0; return; }
    int a = w[0x8A] & 0x3F, ox = (a & 7) << 9, oy = (a >> 3) << 9, cx = get16(w, 0xE2), cy = get16(w, 0xE8), n = 0;
    for (int i = 0; i < (int)sizeof c->ow_snap && n < OW_MAX; i += 2) {
        if (w[MAP16 + i] == c->ow_snap[i] && w[MAP16 + i + 1] == c->ow_snap[i + 1]) continue;
        int x = ox + (i / 2 & 63) * 16, y = oy + (i / 128) * 16;
        if (x + 16 > cx - 16 && x < cx + 272 && y + 16 > cy - 16 && y < cy + 240) put16(w, OW_CELLS + 2 * n++, i);
    }
    put16(w, OW_COUNT, n);
    put16(w, OW_NEXT, 0);
    w[OW_STEP] = 3;
}

static void mode_of_run(SmzCoop *c)
{
    c->sm = smz3_sm_alone();   /* the host sets the mode after the run's ROM is loaded */
    c->smz3 = !c->sm && !smz3_z3_alone();
}

/* SMZ3: each game's flags only while it runs (the other one's are parked behind checksums), items through the queue */
static void smz3_frame(SmzCoop *c, uint8_t *w, size_t wl, const SmzTracker *t)
{
    smz3_game g = c->sram ? smz3_current_game(c->sram, c->sram_len) : SMZ3_GAME_NONE;
    where_game = g == SMZ3_GAME_METROID ? 2 : 1;
    c->cleared = t->cleared;
    if (wl < 0x18000) return;
    if (g == SMZ3_GAME_ZELDA) {
        key_bits(c, w);
        death(c, w);
        if ((w[0x10] == 0x07 || w[0x10] == 0x09) && ++c->frame % TICK_FRAMES == 0) scan(c, w, t);
        c->settle = safe_now(w) ? c->settle + 1 : 0;
        if (c->settle >= SETTLE_FRAMES) apply(c, w);
    } else if (g == SMZ3_GAME_METROID && smz_coop_sm_safe(w)) {
        c->settle = 0;
        if (++c->frame % TICK_FRAMES == 0) smz_coop_sm_scan(c, w, t);
        smz_coop_sm_apply_flags(c, w);
    } else c->settle = 0;
    smz_coop_smz3_queue(c, w, wl, g);
}

void smz_coop_frame(SmzCoop *c, uint8_t *wram, size_t wram_len, const SmzTracker *t)
{
    if (!c->on || !t->started) return;
    mode_of_run(c);
    if (c->smz3) { smz3_frame(c, wram, wram_len, t); return; }
    if (c->sm) {   /* Super Metroid alone: items through the queue, no settle (flags are read at room loads) */
        if (wram_len < 0x10000 || !smz_coop_sm_safe(wram)) return;
        c->cleared = t->cleared;
        if (++c->frame % TICK_FRAMES == 0) smz_coop_sm_scan(c, wram, t);
        smz_coop_sm_apply(c, wram);
        return;
    }
    if (wram_len < 0x18000) return;
    int playing = wram[0x10] == 0x07 || wram[0x10] == 0x09;
    c->cleared = t->cleared;
    if (wram[0x1B]) {   /* indoors: the overworld spot the game keeps for the way out ($7EC14A, $7EC148, $7EC140) */
        c->my_ow[0] = wram[0xC14A] | wram[0xC14B] << 8;
        c->my_ow[1] = wram[0xC148] | wram[0xC149] << 8;
        c->my_ow[2] = c->my_ow[0] || c->my_ow[1] ? (wram[0xC140] & 0x40 ? 2 : 1) : 0;
    }
    ow_cells(c, wram);
    map_heads(c, wram);
    key_bits(c, wram);
    death(c, wram);
    if (playing && ++c->frame % TICK_FRAMES == 0) scan(c, wram, t);
    c->settle = safe_now(wram) ? c->settle + 1 : 0;
    if (c->settle >= SETTLE_FRAMES) apply(c, wram);
}

int smz_coop_events_json(const SmzCoop *c, char *out, size_t cap, int *count)
{
    SjBuf b = {0};
    int n = c->nout < 64 ? c->nout : 64;
    sj_add(&b, "[", 1);
    for (int i = 0; i < n; i++) {
        const SmzCoopEvent *e = &c->out[i];
        if (i) sj_add(&b, ",", 1);
        if (e->kind == SMZ_COOP_LOC) sj_fmt(&b, "{\"t\":\"loc\",\"l\":%d}", e->a);
        else if (e->kind == SMZ_COOP_FLAG) sj_fmt(&b, "{\"t\":\"flag\",\"o\":%d,\"m\":%d}", e->a, e->b);
        else if (e->kind == SMZ_COOP_MFLAG) sj_fmt(&b, "{\"t\":\"mflag\",\"o\":%d,\"m\":%d}", e->a, e->b);
        else if (e->kind == SMZ_COOP_KEY) { sj_fmt(&b, "{\"t\":\"key\",\"i\":%d,\"d\":%d,\"c\":", e->a, e->b); sj_quote(&b, e->cause); sj_add(&b, "}", 1); }
        else if (e->kind == SMZ_COOP_PING) sj_fmt(&b, "{\"t\":\"ping\",\"x\":%d,\"y\":%d}", e->a, e->b);
        else if (e->kind == SMZ_COOP_DIE) sj_add(&b, "{\"t\":\"die\"}", 11);
        else sj_fmt(&b, "{\"t\":\"rup\",\"d\":%d}", e->a);
    }
    sj_add(&b, "]", 1);
    int len = -1;
    *count = 0;
    if (!b.failed && b.n < cap) {
        memcpy(out, b.p, b.n);
        out[b.n] = 0;
        len = (int)b.n;
        *count = n;
    }
    sj_free(&b);
    return len;
}

void smz_coop_sent(SmzCoop *c, int count)
{
    if (count <= 0 || count > c->nout) return;
    memmove(c->out, c->out + count, sizeof c->out[0] * (size_t)(c->nout - count));
    c->nout -= count;
}

/* A partner's check: its item (unless the player has the location already) and its flag */
static void partner_loc(SmzCoop *c, int j, int seat)
{
    const uint8_t *cleared = c->cleared;
    if (j < 0 || j >= SMZ_TRK_MAX_LOCS || (unsigned)j >= smz3_location_count || c->known[j]) return;
    c->known[j] = 1;
    int bit, o = c->sm ? -1 : smz_coop_z3_loc_flag(j, &bit), flag = o >= 0 && o < SMZ_COOP_BLOCK;
    int done = cleared && cleared[j];
    int item = done ? -1 : c->smz3 ? smz_coop_smz3_item(c, j) : c->sm ? smz_coop_sm_item(c, j) : item_for(c, j);
    static const uint8_t RUPEES[] = {0x34, 0x35, 0x36, 0x40, 0x41, 0x46, 0x47, 0x59};   /* the finder's counter sends them */
    int rupees = item >= 0 && !c->sm && c->rupees_shared && memchr(RUPEES, item, sizeof RUPEES);
    int key = !done && item < 0 && !c->sm;   /* a small key: the key events count it */
    int give = item >= 0 && !rupees && c->ngive < SMZ_COOP_GIVE;
    int mark = (rupees || key) && flag && !c->smz3 && c->ngive < SMZ_COOP_GIVE;   /* no item (FF), but its sprite goes */
    if (give || mark) { c->give_loc[c->ngive] = j; c->give_seat[c->ngive] = seat; c->give[c->ngive++] = give ? item : 0xFF; }   /* its flag goes with the item */
    else if (flag) c->room[o] |= (uint8_t)bit;
    else if (c->smz3 && (o = smz_coop_sm_loc_flag(j, &bit)) >= 0) c->sm_locs[o - 0xB0] |= (uint8_t)bit;
    if (item < 0) return;
    if (seat < 0) return;   /* from a state: given back after a reconnect, no news */
    const char *what = c->smz3 ? smz_coop_smz3_item_name(item) : c->sm ? smz_coop_sm_item_name(item) : item_name(item);
    if (seat < 4 && c->names[seat][0]) snprintf(c->notice, sizeof c->notice, "%s found %s", c->names[seat], what);
    else snprintf(c->notice, sizeof c->notice, "Player %d found %s", seat + 1, what);
    c->notice_icon = c->smz3 || c->sm ? NULL : smz_coop_z3_item_icon(item);
    c->notice_seq++;
}

int smz_coop_me_json(const SmzCoop *c, char *out, size_t cap)
{
    return snprintf(out, cap, ",\"me\":{\"tunic\":%d,\"label\":%s}", c->my_tunic & 0xFFFF, c->my_label ? "true" : "false");
}

void smz_coop_take_json(SmzCoop *c, const char *answer)
{
    mode_of_run(c);   /* an answer can come before the first frame */
    const char *state = sj_get(answer, "state"), *log = sj_get(answer, "events");
    long long seat_now = sj_int(sj_get(answer, "seat"), -1);
    if (seat_now >= 0) c->seat = (int)seat_now;
    const char *share = sj_get(sj_get(sj_get(answer, "room"), "options"), "share");
    if (share) c->share_none = !strncmp(share, "\"none\"", 6);
    const char *players = sj_get(sj_get(answer, "room"), "players");
    if (players) { memset(c->where_on, 0, sizeof c->where_on); memset(c->in_room, 0, sizeof c->in_room); }
    for (const char *p = sj_first(players); p; p = sj_next(p)) {
        int s = (int)sj_int(sj_get(p, "seat"), -1);
        if (s < 0 || s >= 4) continue;
        sj_str(sj_get(p, "name"), c->names[s], sizeof c->names[s]);
        c->tunic[s] = (int)sj_int(sj_get(p, "tunic"), 0);
        const char *lb = sj_get(p, "label");
        c->label[s] = !lb || strncmp(lb, "false", 5);
        if (!sj_str(sj_get(p, "sprite"), c->sprite[s], sizeof c->sprite[s])) c->sprite[s][0] = 0;
        const char *w = sj_get(p, "where"), *away = sj_get(p, "away");
        c->in_room[s] = 1;
        c->away[s] = away && !strncmp(away, "true", 4);
        if (!w || (away && !strncmp(away, "true", 4))) continue;
        static const char *const K[5] = {"g", "w", "a", "x", "y"};
        for (int k = 0; k < 5; k++) c->where[s][k] = (int)sj_int(sj_get(w, K[k]), 0);
        c->where_on[s] = c->where[s][0] != 0;
    }
    if (state) {
        for (const char *e = sj_first(sj_get(state, "locs")); e; e = sj_next(e)) partner_loc(c, (int)sj_int(e, -1), -1);
        const char *flags = sj_get(state, "flags");
        for (int o = 0; flags && o < SMZ_COOP_BLOCK; o++) {
            char key[8];
            snprintf(key, sizeof key, "%d", o);
            const char *v = sj_get(flags, key);
            if (v) c->room[o] |= (uint8_t)(sj_int(v, 0) & ~loc_bits(o));
        }
        const char *mflags = sj_get(state, "mflags");
        for (int o = 0; mflags && o < SMZ_COOP_SM_BLOCK; o++) {
            char key[8];
            snprintf(key, sizeof key, "%d", o);
            const char *v = sj_get(mflags, key);
            if (v) c->sm_room[o] |= (uint8_t)sj_int(v, 0);
        }
        int i = 0;
        for (const char *e = sj_first(sj_get(state, "keys")); e && i < SMZ_COOP_KEYS; e = sj_next(e), i++) {
            c->key_room[i] = (int)sj_int(e, 0);
            c->key_new[i] = 1;
        }
    }
    for (const char *e = sj_first(log); e; e = sj_next(e)) {
        char kind[8] = "";
        sj_str(sj_get(e, "kind"), kind, sizeof kind);
        int seat = (int)sj_int(sj_get(e, "seat"), -1), mine = seat == c->seat;
        if (!strcmp(kind, "loc") && !mine) partner_loc(c, (int)sj_int(sj_get(e, "l"), -1), seat);
        else if (!strcmp(kind, "flag") && !mine) {
            int o = (int)sj_int(sj_get(e, "o"), -1);
            if (o >= 0 && o < SMZ_COOP_BLOCK) c->room[o] |= (uint8_t)(sj_int(sj_get(e, "m"), 0) & ~loc_bits(o));
        } else if (!strcmp(kind, "mflag") && !mine) {
            int o = (int)sj_int(sj_get(e, "o"), -1);
            if (o >= 0 && o < SMZ_COOP_SM_BLOCK) c->sm_room[o] |= (uint8_t)sj_int(sj_get(e, "m"), 0);
        } else if (!strcmp(kind, "keys")) {
            int i = (int)sj_int(sj_get(e, "i"), -1);
            if (i >= 0 && i < SMZ_COOP_KEYS) { c->key_room[i] = (int)sj_int(sj_get(e, "k"), 0); c->key_new[i] = 1; }
        } else if (!strcmp(kind, "rup") && !mine) c->rup_in += (int)sj_int(sj_get(e, "d"), 0);
        else if (!strcmp(kind, "die") && !mine && !state && seat >= 0 && seat < 4) {   /* a reconnect's log holds old ones too */
            if (c->names[seat][0]) snprintf(c->notice, sizeof c->notice, "%s died", c->names[seat]);
            else snprintf(c->notice, sizeof c->notice, "Player %d died", seat + 1);
            c->notice_icon = NULL;
            c->notice_seq++;
        }
        else if (!strcmp(kind, "ping") && !mine && !state && seat >= 0 && seat < 4) {   /* a reconnect's log holds old pings: not shown */
            c->ping_x[seat] = (int)sj_int(sj_get(e, "x"), 0);
            c->ping_y[seat] = (int)sj_int(sj_get(e, "y"), 0);
            c->ping_seq[seat]++;
            if (c->names[seat][0]) snprintf(c->notice, sizeof c->notice, "%s marked the map", c->names[seat]);
            else snprintf(c->notice, sizeof c->notice, "Player %d marked the map", seat + 1);
            c->notice_icon = NULL;
            c->notice_seq++;
        }
    }
    long long seq = sj_int(sj_get(answer, "seq"), -1);
    if (seq >= 0) c->since = seq;
}

void smz_coop_ping(SmzCoop *c, int x, int y)
{
    if (!c->on || c->seat < 0 || c->seat > 3) return;
    push(c, SMZ_COOP_PING, x, y, NULL);
    c->ping_x[c->seat] = x;
    c->ping_y[c->seat] = y;
    c->ping_seq[c->seat]++;
}

void smz_coop_where(const uint8_t *w, size_t len, int out[5])
{
    memset(out, 0, sizeof(int) * 5);
    if (len < 0x10000) return;
    if (smz3_sm_alone() || (!smz3_z3_alone() && where_game == 2)) { smz_coop_sm_where(w, out); return; }
    int m = w[0x10];
    if (m < 0x06 || m == 0x14 || m == 0x17 || m > 0x18) return;   /* title, file select, attract, reset, ending: nowhere yet */
    out[0] = 1;
    out[1] = (w[SAVE + 0x3CA] & 0x40 ? 1 : 0) | (w[0x1B] ? 2 : 0) | ((w[0x40C] + 1) & 0xFF) << 2;   /* dark, indoors, dungeon + 1 */
    out[2] = w[0x1B] ? (w[0xA0] | w[0xA1] << 8) : w[0x8A];
    out[3] = w[0x22] | w[0x23] << 8;
    out[4] = w[0x20] | w[0x21] << 8;
}
