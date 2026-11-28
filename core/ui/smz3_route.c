#include "smz3_route.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Map Rando's item names, the tracker's, and where Super Metroid's RAM says the player has one (bit 0: a maximum above its start). */
typedef struct { const char *mr, *name; uint16_t addr, bit; } RouteKind;
static const RouteKind KINDS[] = {
    {"Missile", "Missiles", 0x9C8, 0}, {"Super", "Super Missiles", 0x9CC, 0}, {"PowerBomb", "Power Bombs", 0x9D0, 0},
    {"ETank", "Energy Tank", 0x9C4, 0}, {"ReserveTank", "Reserve Tank", 0x9D4, 0},
    {"Varia", "Varia", 0x9A4, 0x0001}, {"SpringBall", "Spring Ball", 0x9A4, 0x0002}, {"Morph", "Morph Ball", 0x9A4, 0x0004},
    {"ScrewAttack", "Screw Attack", 0x9A4, 0x0008}, {"Gravity", "Gravity", 0x9A4, 0x0020}, {"HiJump", "Hi-Jump", 0x9A4, 0x0100},
    {"SpaceJump", "Space Jump", 0x9A4, 0x0200}, {"WallJump", "Wall Jump", 0x9A4, 0x0400}, {"Bombs", "Bombs", 0x9A4, 0x1000},
    {"SpeedBooster", "Speed Booster", 0x9A4, 0x2000}, {"Grapple", "Grapple", 0x9A4, 0x4000}, {"XRayScope", "X-Ray", 0x9A4, 0x8000},
    {"Wave", "Wave Beam", 0x9A8, 0x0001}, {"Ice", "Ice Beam", 0x9A8, 0x0002}, {"Spazer", "Spazer", 0x9A8, 0x0004},
    {"Plasma", "Plasma Beam", 0x9A8, 0x0008}, {"Charge", "Charge Beam", 0x9A8, 0x1000},
};
#define KIND_COUNT (int)(sizeof KINDS / sizeof *KINDS)

static const RouteKind *kind_of(const char *mr)
{
    for (int i = 0; i < KIND_COUNT; i++) if (!strcmp(KINDS[i].mr, mr)) return &KINDS[i];
    return NULL;
}

static int owned(const char *mr, const uint8_t *wram, size_t len)
{
    const RouteKind *k = kind_of(mr);
    if (!k || !wram || k->addr + 1u >= len) return 0;
    unsigned w = wram[k->addr] | wram[k->addr + 1] << 8;
    if (k->bit) return (w & k->bit) != 0;
    return k->addr == 0x9C4 ? w > 99 : w > 0;   /* energy starts at 99 */
}

/* The next JSON string from *p into out (escapes kept as their character), 0 when there is none before the end. */
static int next_string(const char **p, char *out, size_t cap)
{
    const char *s = strchr(*p, '"');
    if (!s) return 0;
    size_t n = 0;
    for (s++; *s && *s != '"'; s++) {
        if (*s == '\\' && s[1]) s++;
        if (n + 1 < cap) out[n++] = *s;
    }
    out[n] = 0;
    *p = *s ? s + 1 : s;
    return 1;
}

static void parse(SmzRoute *r)
{
    r->steps = r->count = 0;
    const char *p = strchr(r->json, '[');
    if (!p) return;
    p++;
    int depth = 0, start = -1;
    for (; *p; p++) {
        if (*p == '"') {   /* an item: three strings */
            if (r->count >= SMZ_ROUTE_ITEMS) return;
            SmzRouteItem *it = &r->item[r->count];
            const char *q = p;
            if (!next_string(&q, it->item, sizeof it->item) || !next_string(&q, it->area, sizeof it->area) || !next_string(&q, it->room, sizeof it->room)) return;
            r->count++;
            p = q - 1;
        } else if (*p == '[' && ++depth == 1) {
            if (r->steps >= SMZ_ROUTE_STEPS) return;
            start = r->count;
            r->first[r->steps] = (unsigned char)start;
        } else if (*p == ']' && depth-- == 1) {
            if (r->count > start) r->first[++r->steps] = (unsigned char)r->count;
        } else if (*p == ']' && depth < 0) break;
    }
}

int smz_route_text(char *out, size_t cap, const char *route_json)
{
    int n = snprintf(out, cap, "used=0\nshown=0\nrooms=1\n%s\n", route_json ? route_json : "");
    return n < 0 || (size_t)n >= cap ? -1 : n;
}

static int line_int(const char *file, const char *key)
{
    const char *p = strstr(file, key);
    return p ? atoi(p + strlen(key)) : 0;
}

static int setting_is(const char *settings, const char *key, const char *value)
{
    char pat[48];
    snprintf(pat, sizeof pat, "\"%s\":\"%s\"", key, value);
    return settings && strstr(settings, pat) != NULL;
}

void smz_route_load(SmzRoute *r, const char *file, const char *settings, int online)
{
    memset(r, 0, sizeof *r);
    if (file) {
        r->used = line_int(file, "used=");
        r->shown = line_int(file, "shown=");
        r->no_rooms = !line_int(file, "rooms=");
        const char *j = strchr(file, '[');
        if (j) snprintf(r->json, sizeof r->json, "%.*s", (int)strcspn(j, "\r\n"), j);
        parse(r);
    }
    const char *c = settings ? strstr(settings, "\"routeCount\":") : NULL;
    r->total = c ? atoi(c + 13) : 0;
    if (online || (settings && strstr(settings, "\"defaultRules\":true"))) r->mode = SMZ_ROUTE_RANKED;
    else if (setting_is(settings, "routeHelps", "all")) r->mode = SMZ_ROUTE_ALL;
    else if (setting_is(settings, "routeHelps", "limited")) r->mode = SMZ_ROUTE_LIMITED;
    else r->mode = SMZ_ROUTE_OFF;
    if ((r->mode == SMZ_ROUTE_ALL || r->mode == SMZ_ROUTE_LIMITED) && !r->steps) r->mode = SMZ_ROUTE_NONE;
}

int smz_route_save(const SmzRoute *r, char *out, size_t cap)
{
    int n = snprintf(out, cap, "used=%d\nshown=%d\nrooms=%d\n%s\n", r->used, r->shown, !r->no_rooms, r->json);
    return n < 0 || (size_t)n >= cap ? -1 : n;
}

static int step_done(const SmzRoute *r, int s, const uint8_t *wram, size_t len)
{
    for (int i = r->first[s]; i < r->first[s + 1]; i++) if (!owned(r->item[i].item, wram, len)) return 0;
    return 1;
}

static int current(const SmzRoute *r, const uint8_t *wram, size_t len)
{
    for (int s = 0; s < r->steps; s++) if (!step_done(r, s, wram, len)) return s;
    return r->steps;
}

static int seen(const SmzRoute *r, int s, int cur) { return s < r->shown || (r->mode == SMZ_ROUTE_ALL && s == cur); }

/* The step A would show: the first one not done and not seen, -1 when none. */
static int next_hidden(const SmzRoute *r, const uint8_t *wram, size_t len)
{
    int cur = current(r, wram, len);
    for (int s = cur; s < r->steps; s++) if (!step_done(r, s, wram, len) && !seen(r, s, cur)) return s;
    return -1;
}

int smz_route_can_reveal(const SmzRoute *r, const uint8_t *wram, size_t wram_len)
{
    if (r->mode != SMZ_ROUTE_ALL && r->mode != SMZ_ROUTE_LIMITED) return 0;
    if (r->mode == SMZ_ROUTE_LIMITED && r->used >= r->total) return 0;
    return next_hidden(r, wram, wram_len) >= 0;
}

int smz_route_reveal(SmzRoute *r, const uint8_t *wram, size_t wram_len)
{
    if (!smz_route_can_reveal(r, wram, wram_len)) return 0;
    r->shown = next_hidden(r, wram, wram_len) + 1;
    if (r->mode == SMZ_ROUTE_LIMITED) r->used++;
    return 1;
}

void smz_route_toggle_rooms(SmzRoute *r) { r->no_rooms = !r->no_rooms; }

static SmzRouteLine *add(SmzRouteLine *out, int *n, int cap, int kind, int step, const char *left, const char *right)
{
    if (*n >= cap) return NULL;
    SmzRouteLine *l = &out[(*n)++];
    memset(l, 0, sizeof *l);
    l->kind = kind;
    l->step = step;
    snprintf(l->left, sizeof l->left, "%s", left ? left : "");
    snprintf(l->right, sizeof l->right, "%s", right ? right : "");
    return l;
}

static const char *name_of(const char *mr)
{
    const RouteKind *k = kind_of(mr);
    return k ? k->name : mr;
}

static void items_of(const SmzRoute *r, int s, SmzRouteLine *out, int *n, int cap)
{
    for (int i = r->first[s]; i < r->first[s + 1]; i++) {
        const SmzRouteItem *it = &r->item[i];
        char where[80] = "";
        if (!r->no_rooms) snprintf(where, sizeof where, "%s, %s", it->area, it->room);
        SmzRouteLine *l = add(out, n, cap, SMZ_RL_ITEM, s, name_of(it->item), where);
        if (l && !r->no_rooms) { snprintf(l->area, sizeof l->area, "%s", it->area); snprintf(l->room, sizeof l->room, "%s", it->room); }
    }
}

int smz_route_lines(const SmzRoute *r, const uint8_t *wram, size_t wram_len, SmzRouteLine *out, int cap)
{
    int n = 0, cur = r->steps ? current(r, wram, wram_len) : 0;
    char right[80], text[64];
    if (r->mode == SMZ_ROUTE_ALL || r->mode == SMZ_ROUTE_LIMITED) {
        if (cur < r->steps) snprintf(right, sizeof right, "Step %d of %d", cur + 1, r->steps);
        else snprintf(right, sizeof right, "All %d steps done", r->steps);
    } else right[0] = 0;
    add(out, &n, cap, SMZ_RL_HEAD, 0, "Map Rando route", right);
    if (r->mode == SMZ_ROUTE_OFF || r->mode == SMZ_ROUTE_RANKED) {
        add(out, &n, cap, SMZ_RL_NOTE, 0, "Spoilers are off in this mode", NULL);
        add(out, &n, cap, SMZ_RL_NOTE, 0, "Cozy Map Rando shows it, custom runs with Helps.", NULL);
        add(out, &n, cap, SMZ_RL_NOTE, 0, "Ranked and online runs never show it.", NULL);
        return n;
    }
    if (r->mode == SMZ_ROUTE_NONE) {
        add(out, &n, cap, SMZ_RL_NOTE, 0, "This seed has no route", NULL);
        add(out, &n, cap, SMZ_RL_NOTE, 0, "Seeds that come with the game carry none.", NULL);
        return n;
    }
    if (r->mode == SMZ_ROUTE_LIMITED) {
        snprintf(text, sizeof text, "%d of %d helps left", r->total - r->used > 0 ? r->total - r->used : 0, r->total);
        add(out, &n, cap, SMZ_RL_NOTE, 0, text, NULL);
    }
    int lo = -1, hi = -1, hidden = 0;
    for (int s = 0; s < r->steps; s++) {
        if (step_done(r, s, wram, wram_len)) {
            size_t k = 0;
            text[0] = 0;
            for (int i = r->first[s]; i < r->first[s + 1] && k + 1 < sizeof text; i++) {
                int w = snprintf(text + k, sizeof text - k, "%s%s", i > r->first[s] ? ", " : "", name_of(r->item[i].item));
                k = w < 0 ? sizeof text : k + (size_t)w;
            }
            add(out, &n, cap, SMZ_RL_DONE, s, text, NULL);
        } else if (seen(r, s, cur)) {
            add(out, &n, cap, s == cur ? SMZ_RL_NEXT : SMZ_RL_LATER, s, s == cur ? "Next" : "Later", NULL);
            items_of(r, s, out, &n, cap);
        } else if (s == cur) {
            add(out, &n, cap, SMZ_RL_NEXT, s, "Next", NULL);
            add(out, &n, cap, SMZ_RL_NOTE, s, "Hidden until you show it", NULL);
        } else {
            if (lo < 0) lo = s;
            hi = s;
            hidden++;
        }
    }
    if (hidden == 1) snprintf(text, sizeof text, "Step %d hidden", lo + 1);
    else if (hidden && hidden == hi - lo + 1) snprintf(text, sizeof text, "Steps %d to %d hidden", lo + 1, hi + 1);
    else if (hidden) snprintf(text, sizeof text, "%d steps hidden", hidden);
    if (hidden) add(out, &n, cap, SMZ_RL_HIDDEN, lo, text, NULL);
    const char *a = smz_route_can_reveal(r, wram, wram_len) ? "Show next step"
                    : r->mode == SMZ_ROUTE_LIMITED && r->used >= r->total && next_hidden(r, wram, wram_len) >= 0 ? "No helps left" : "";
    add(out, &n, cap, SMZ_RL_KEYS, 0, a, r->no_rooms ? "Show rooms" : "Hide rooms");
    return n;
}
