#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "smz3_runlogic.h"
#include "smz3_itemnames.h"
#include "smz3_state.h"

static const char *find_key(const char *json, const char *key)
{
    char pat[96];
    snprintf(pat, sizeof pat, "\"%s\":", key);
    const char *p = strstr(json, pat);
    return p ? p + strlen(pat) : NULL;
}

static int json_int(const char *json, const char *key, int def)
{
    const char *p = find_key(json, key);
    if (!p) return def;
    if (*p == '"') p++;
    return atoi(p);
}

static int json_enum(const char *json, const char *key, const char *const *names, int n, int def)
{
    const char *p = find_key(json, key);
    if (!p || *p != '"') return def;
    p++;
    for (int i = 0; i < n; i++) if (!strncmp(p, names[i], strlen(names[i])) && p[strlen(names[i])] == '"') return i;
    return def;
}

int smz_logic_settings(const char *json, SmzSettings *s)
{
    static const char *const KEYS[] = {"None", "Zelda", "SuperMetroid", "Both"};
    static const char *const RULES[] = {"Anywhere", "DungeonsAndMetroid", "CrystalDungeonsAndMetroid", "SameGame", "OppositeGame"};
    smz_settings_defaults(s);
    s->seed = json_int(json, "seed", 0);
    s->keysanity = json_enum(json, "keysanity", KEYS, 4, 0);
    s->placement_rule = json_enum(json, "itemPlacement", RULES, 5, 0);
    s->ganon_crystals = json_int(json, "ganonCrystals", 7);
    s->gt_crystals = json_int(json, "ganonsTowerCrystals", 7);
    s->tourian_bosses = json_int(json, "tourianBosses", 4);
    const char *p = find_key(json, "logic");
    if (!p || *p != '{') return 0;
    for (p++; *p && *p != '}';) {
        if (*p == ',') { p++; continue; }
        if (*p != '"') break;
        const char *q = strchr(p + 1, '"');
        if (!q) break;
        char name[96];
        snprintf(name, sizeof name, "%.*s", (int)(q - p - 1), p + 1);
        p = q + 1;
        if (*p == ':') p++;
        int v = !strncmp(p, "true", 4) ? 1 : !strncmp(p, "false", 5) ? 0 : atoi(p);
        smz_setting_set(s, name, v);
        while (*p && *p != ',' && *p != '}') p++;
    }
    return 0;
}

/* SMZ_LOC_NAMES id -> index in smz3_locations (-1: none), filled once by smz_logic_build. */
static short loc_of_id[512];
static int loc_ready;

static void map_ids(void)
{
    if (loc_ready) return;
    static uint8_t named[512];   /* the first name with an id is the one it stands for */
    for (int i = 0; i < 512; i++) loc_of_id[i] = -1;
    for (int q = 0; q < SMZ_LOC_NAME_COUNT; q++) {
        int id = SMZ_LOC_NAMES[q].id;
        if (id < 0 || id >= 512 || named[id]) continue;
        named[id] = 1;
        for (unsigned j = 0; j < smz3_location_count; j++)
            if (!strcmp(SMZ_LOC_NAMES[q].name, smz3_locations[j].id)) { loc_of_id[id] = (short)j; break; }
    }
    loc_ready = 1;
}

int smz_logic_build(SmzLogic *l, const char *json)
{
    SmzSettings s, eff;
    l->valid = 0;
    map_ids();
    const char *plando = find_key(json, "plandoYaml");
    if (plando && *plando == '"' && plando[1] != '"') return -1;
    smz_logic_settings(json, &s);
    l->valid = smz_fill_valid(&l->seed, &s, &eff) == 0;
    return l->valid ? 0 : -1;
}

size_t smz_logic_size(void) { return sizeof(SmzLogic); }

int smz_logic_item_at(const SmzLogic *l, int j)
{
    if (!l->valid || j < 0 || (unsigned)j >= smz3_location_count) return -1;
    for (int id = 0; id < 512; id++) if (loc_of_id[id] == j) return l->seed.world.item_at[id];
    return -1;
}

int smz_logic_reachable(const SmzLogic *l, const int *items, int n, uint8_t *in_logic, int cap)
{
    if (!l->valid) return 0;
    int all[1100], na = smz_assumed_items(&l->seed, all, 600);
    for (int i = 0; i < n && na < 1100; i++) all[na++] = items[i];
    int ids[512];
    int k = smz_reachable(&l->seed, all, na, ids, 512), count = 0;
    memset(in_logic, 0, (size_t)cap);
    for (int i = 0; i < k; i++) {
        int j = ids[i] >= 0 && ids[i] < 512 ? loc_of_id[ids[i]] : -1;
        if (j >= 0 && j < cap && !in_logic[j]) { in_logic[j] = 1; count++; }
    }
    return count;
}

/* ---------- a way to the goal (smz_logic_route) ---------- */

#include "smz3_world.h"
#include "smz3_world_gen.h"

/* The ALttP boss rooms a goal names (zboss:<room>), each in its dungeon. */
static const struct { int room, region; } ZBOSS_REGION[] = {
    {0xC8, REG_EasternPalace}, {0x33, REG_DesertPalace}, {0x07, REG_TowerOfHera}, {0x5A, REG_PalaceOfDarkness}, {0x06, REG_SwampPalace},
    {0x29, REG_SkullWoods}, {0xAC, REG_ThievesTown}, {0xDE, REG_IcePalace}, {0x90, REG_MiseryMire}, {0xA4, REG_TurtleRock}};
/* zdungeon:<id> ($7E040C, the dungeon Link is in) */
static const struct { int id, region; } ZDUNGEON_REGION[] = {
    {0x00, REG_HyruleCastle}, {0x02, REG_HyruleCastle}, {0x04, REG_EasternPalace}, {0x06, REG_DesertPalace}, {0x08, REG_CastleTower},
    {0x0A, REG_SwampPalace}, {0x0C, REG_PalaceOfDarkness}, {0x0E, REG_MiseryMire}, {0x10, REG_SkullWoods}, {0x12, REG_IcePalace},
    {0x14, REG_TowerOfHera}, {0x16, REG_ThievesTown}, {0x18, REG_TurtleRock}, {0x1A, REG_GanonsTower}};

/* What the goal needs: a region whose reward/boss, a region any of whose checks (region_any), a location, or a count. */
typedef struct { const SmzGoal *g; int loc_id, region, region_any, sm_area; } GoalTest;

static int sm_area_of(int region)
{
    switch (region) {
    case REG_CentralCrateria: case REG_WestCrateria: case REG_EastCrateria: return 0;
    case REG_BlueBrinstar: case REG_GreenBrinstar: case REG_KraidsLair: case REG_PinkBrinstar: case REG_RedBrinstar: return 1;
    case REG_UpperNorfairWest: case REG_UpperNorfairEast: case REG_UpperNorfairCrocomire: case REG_LowerNorfairWest: case REG_LowerNorfairEast: return 2;
    case REG_WreckedShip: return 3;
    case REG_OuterMaridia: case REG_InnerMaridia: return 4;
    default: return -1;
    }
}

/* -1: the logic can't test this goal, else whether it is met with p and the reachable ids */
static int goal_met(const SmzWorld *w, const GoalTest *t, const SmzProg *p, const uint8_t *reach)
{
    switch (t->g->kind) {
    case GOAL_LOC: return t->loc_id >= 0 ? reach[t->loc_id] : -1;
    case GOAL_AGA: return p->rewards[REWARD_Agahnim] > 0;
    case GOAL_SMBOSS: return t->g->value >= 0 && t->g->value < 4 ? p->bosses[BOSS_Kraid + t->g->value] : -1;
    case GOAL_SMBOSSES: return p->bosses[BOSS_Kraid] + p->bosses[BOSS_Phantoon] + p->bosses[BOSS_Draygon] + p->bosses[BOSS_Ridley] >= t->g->value;
    case GOAL_CRYSTALS: return p->rewards[REWARD_CrystalBlue] + p->rewards[REWARD_CrystalRed] >= t->g->value;
    case GOAL_ZBOSS: return t->region >= 0 ? region_can_retrieve_reward(w, t->region, p, false) : -1;
    case GOAL_ZDUNGEON: case GOAL_SMAREA:
        if (t->region_any < 0 && t->sm_area < 0) return -1;
        for (int i = 0; i < SMZ_LOC_COUNT; i++) {
            int r = SMZ_LOCS[i].region, id = SMZ_LOCS[i].id;
            if (id >= 0 && id < 512 && reach[id] && (r == t->region_any || (t->sm_area >= 0 && sm_area_of(r) == t->sm_area))) return 1;
        }
        return 0;
    default: return -1;
    }
}

static uint8_t g_reach[512];   /* the checks in logic at expand's last sphere */

/* Collects sphere by sphere from base, never taking skip[id] checks, until the goal is met (returns the sphere, >= 1) or
 * nothing new opens (0; with an untestable goal, everything reachable is taken and the last sphere is returned). */
static int expand(const SmzLogic *l, const GoalTest *t, const int *base, int nbase, const uint8_t *taken0, const uint8_t *skip,
                  uint8_t *taken, uint8_t *sphere_of)
{
    static int inv[1100], ids[512];
    uint8_t *reach = g_reach;
    const SmzWorld *w = &l->seed.world;
    int n = nbase < 1100 ? nbase : 1100, last = 0;
    memcpy(inv, base, (size_t)n * sizeof inv[0]);
    memcpy(taken, taken0, 512);
    memset(sphere_of, 0, 512);
    for (int s = 1; s < 120; s++) {
        SmzProg p;
        int k = smz_reachable_prog(&l->seed, inv, n, ids, 512, &p);
        memset(reach, 0, 512);
        for (int i = 0; i < k; i++) if (ids[i] >= 0 && ids[i] < 512) reach[ids[i]] = 1;
        int met = goal_met(w, t, &p, reach);
        if (met == 1) return s;
        int fresh = 0;
        for (int i = 0; i < k; i++) {
            int id = ids[i];
            if (id < 0 || id >= 512 || taken[id] || skip[id]) continue;
            taken[id] = 1; sphere_of[id] = (uint8_t)s; fresh++;
            int item = w->item_at[id];
            if (item > 0 && n < 1100) inv[n++] = item;
        }
        if (fresh) last = s;
        if (!fresh) return met < 0 && last ? last : 0;
    }
    return 0;
}

int smz_logic_route(const SmzLogic *l, const int *items, int n, const uint8_t *cleared, const SmzGoal *goal, SmzRoute *out)
{
    memset(out, 0, sizeof *out);
    out->goal_loc = -1;
    if (!l->valid) return -1;
    map_ids();
    GoalTest t = {goal, -1, -1, -1, -1};
    if (goal->kind == GOAL_LOC && goal->value >= 0 && (unsigned)goal->value < smz3_location_count) {
        for (int id = 0; id < 512; id++) if (loc_of_id[id] == goal->value) t.loc_id = id;
        out->goal_loc = goal->value;
    }
    if (goal->kind == GOAL_ZBOSS)
        for (unsigned i = 0; i < sizeof ZBOSS_REGION / sizeof ZBOSS_REGION[0]; i++) if (ZBOSS_REGION[i].room == goal->value) t.region = ZBOSS_REGION[i].region;
    if (goal->kind == GOAL_ZDUNGEON)
        for (unsigned i = 0; i < sizeof ZDUNGEON_REGION / sizeof ZDUNGEON_REGION[0]; i++) if (ZDUNGEON_REGION[i].id == goal->value) t.region_any = ZDUNGEON_REGION[i].region;
    if (goal->kind == GOAL_SMAREA && goal->value >= 0 && goal->value < 5) t.sm_area = goal->value;

    static int base[1100];
    int nb = smz_assumed_items(&l->seed, base, 600);
    for (int i = 0; i < n && nb < 1100; i++) base[nb++] = items[i];
    static uint8_t taken0[512], skip[512], taken[512], sphere_of[512], best[512];
    memset(taken0, 0, sizeof taken0);
    for (int id = 0; id < 512; id++) if (loc_of_id[id] >= 0 && cleared[loc_of_id[id]]) taken0[id] = 1;
    memset(skip, 0, sizeof skip);
    {   /* untestable goal: every reachable check is taken, nothing stops early */
        SmzProg p; static uint8_t none[512];
        memset(&p, 0, sizeof p);
        out->whole = goal_met(&l->seed.world, &t, &p, none) < 0;
    }
    int s = expand(l, &t, base, nb, taken0, skip, taken, sphere_of);
    if (!s) return 0;   /* not reachable */
    out->reached = 1;
    if (s == 1 && !out->whole) {   /* met before collecting anything */
        out->already = 1;
        if (t.loc_id >= 0) { out->n = 1; out->loc[0] = out->goal_loc; out->sphere[0] = 1; }
        return 0;
    }
    /* leave out each collected check, last first, when the goal is still met without it. Leaving one out can move the goal
     * a sphere later and bring in checks not tested yet: those are tested in another round. */
    static int order[512];
    static uint8_t tested[512];
    memset(tested, 0, sizeof tested);
    const SmzWorld *w = &l->seed.world;
    for (int round = 0; round < 40; round++) {
        int no = 0;
        for (int sp = 120; sp >= 1; sp--)
            for (int id = 511; id >= 0; id--) if (sphere_of[id] == sp && id != t.loc_id && !tested[id] && !skip[id]) order[no++] = id;
        if (!no) break;
        for (int i = 0; i < no; i++) {
            int id = order[i];
            tested[id] = 1;
            skip[id] = 1;
            if (w->item_at[id] <= 0) continue;
            if (out->whole) {   /* everything: needed when something else opens only with it */
                static uint8_t t2[512], s2[512];
                expand(l, &t, base, nb, taken0, skip, t2, s2);
                int lost = 0;
                for (int j = 0; j < 512 && !lost; j++) if (taken[j] && !taken0[j] && !g_reach[j]) lost = 1;   /* a check no longer in logic */
                if (lost) skip[id] = 0;
            } else {
                static uint8_t s2[512];
                if (!expand(l, &t, base, nb, taken0, skip, best, s2)) skip[id] = 0;
            }
        }
        expand(l, &t, base, nb, taken0, skip, best, sphere_of);   /* where the goal is met now */
    }
    expand(l, &t, base, nb, taken0, skip, taken, sphere_of);
    for (int sp = 1; sp < 120 && out->n < SMZ_ROUTE_MAX; sp++)
        for (int id = 0; id < 512 && out->n < SMZ_ROUTE_MAX; id++)
            if (sphere_of[id] == sp && !skip[id] && loc_of_id[id] >= 0 && id != t.loc_id && w->item_at[id] > 0) {
                out->loc[out->n] = loc_of_id[id]; out->sphere[out->n++] = (uint8_t)sp;
            }
    if (t.loc_id >= 0 && out->n < SMZ_ROUTE_MAX) {   /* then the goal itself */
        int last = out->n ? out->sphere[out->n - 1] + 1 : 1;
        out->loc[out->n] = out->goal_loc; out->sphere[out->n++] = (uint8_t)last;
    }
    return 0;
}
