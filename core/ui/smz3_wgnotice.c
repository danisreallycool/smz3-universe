#include <stdio.h>
#include <string.h>
#include "smz3_wgnotice.h"
#include "smz3_json.h"

static int counter_of(const char *key)
{
    for (int i = 0; i < SMC_COUNT; i++) if (!strcmp(smz_counter_key(i), key)) return i;
    return -1;
}

void smz_wg_load(SmzWgNotice *w, const char *json)
{
    memset(w, 0, sizeof *w);
    const char *goals = json ? sj_get(json, "goals") : NULL;
    for (const char *e = goals ? sj_first(goals) : NULL; e && w->n < SMZ_WG_MAX; e = sj_next(e)) {
        char key[24];
        if (sj_str(sj_get(e, "key"), key, sizeof key) < 0) continue;
        int c = counter_of(key);
        if (c < 0) continue;   /* a goal the server counts itself (dailies) */
        SmzWgGoal *g = &w->g[w->n++];
        if (sj_str(sj_get(e, "title"), g->title, sizeof g->title) < 0) snprintf(g->title, sizeof g->title, "%s", key);
        if (sj_str(sj_get(e, "sprite"), g->sprite, sizeof g->sprite) < 0) g->sprite[0] = 0;
        g->counter = c;
        g->target = sj_int(sj_get(e, "target"), 0);
        g->total = sj_int(sj_get(e, "total"), 0);
        long long step = sj_int(sj_get(e, "min"), 1), cap = sj_int(sj_get(e, "perRun"), 0);
        g->step = step > 0 ? (unsigned)step : 1;
        g->per_run = cap > 0 ? (unsigned)cap : 0;
    }
}

int smz_wg_check(SmzWgNotice *w, const SmzCounters *c, SmzWgEvent *ev)
{
    if (!w->primed) {
        for (int i = 0; i < w->n; i++) w->g[i].at_read = w->g[i].shown = c->n[w->g[i].counter];
        w->primed = 1;
        return 0;
    }
    for (int i = 0; i < w->n; i++) {
        SmzWgGoal *g = &w->g[i];
        uint32_t now = c->n[g->counter];
        if (g->per_run && now > g->per_run) now = g->per_run;
        if (now < g->shown) { g->shown = now; if (now < g->at_read) g->at_read = now; continue; }   /* a state loaded took it back */
        if (now / g->step <= g->shown / g->step) continue;
        g->shown = now;
        snprintf(ev->title, sizeof ev->title, "%s", g->title);
        snprintf(ev->sprite, sizeof ev->sprite, "%s", g->sprite);
        ev->added = g->step;
        ev->total = g->total + (now - g->at_read);
        ev->target = g->target;
        return 1;
    }
    return 0;
}
