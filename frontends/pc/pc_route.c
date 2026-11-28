#include "pc_route.h"

#include <stdlib.h>
#include <string.h>

#include "pc_store.h"
#include "smz3_sm.h"

static SmzRoute route;
static int on, at_slot;

static void save(void)
{
    static char t[SMZ_ROUTE_JSON + 64];
    int n = smz_route_save(&route, t, sizeof t);
    if (n > 0) store_write(store_path("runs/slot%d.route", at_slot), t, (size_t)n);
}

void route_open(int slot, const SmzRun *run)
{
    on = smz_sm_is_maprando(run->settings);
    at_slot = slot;
    size_t n = 0;
    char *t = on ? (char *)store_read(store_path("runs/slot%d.route", slot), &n) : NULL;
    if (t) t[n] = 0;   /* store_read leaves the byte after the file free */
    smz_route_load(&route, t, run->settings, 0);
    free(t);
}

SmzRoute *route_get(void) { return on ? &route : NULL; }
void route_reveal(const uint8_t *wram, size_t wram_len) { if (on && smz_route_reveal(&route, wram, wram_len)) save(); }
void route_rooms(void) { if (on) { smz_route_toggle_rooms(&route); save(); } }
void route_ranked(void) { route.mode = SMZ_ROUTE_RANKED; }
