/* smz_logic_route: for seeds and every goal kind, the route is found, and collecting only its checks (sphere by sphere,
 * from nothing) reaches the goal. Build with the core sources (every .c under core but the tests and gen_rom.c) and the generated
 * *_ips_data.c files, e.g. gcc -Icore -Icore/gen -Icore/ui -Icore/common -Icore/smgen -Icore/z3gen -Ifrontends/pc ... */
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "smz3_runlogic.h"
#include "smz3_state.h"

static int locindex(const char *id) { for (unsigned j = 0; j < smz3_location_count; j++) if (!strcmp(smz3_locations[j].id, id)) return (int)j; return -1; }

int main(void)
{
    static SmzLogic l;
    static SmzRoute r;
    static uint8_t cleared[512];
    const char *goals[] = {"smboss:0", "smboss:1", "smboss:2", "smboss:3", "zboss:c8", "zboss:5a", "zboss:a4", "aga", "crystals:3", "crystals:7",
                           "smbosses:2", "zdungeon:c", "smarea:4", "smarea:5", "loc:VARIA"};
    int bad = 0, total = 0;
    clock_t t0 = clock();
    for (int seed = 1; seed <= 6; seed++) {
        char json[64];
        snprintf(json, sizeof json, "{\"seed\":%d}", 4242 + seed * 101);
        if (smz_logic_build(&l, json)) { printf("seed %d: no fill\n", seed); bad++; continue; }
        for (unsigned g = 0; g < sizeof goals / sizeof goals[0]; g++) {
            SmzGoal goal;
            char text[32];
            if (!strcmp(goals[g], "loc:VARIA")) snprintf(text, sizeof text, "loc:%d", locindex("KraidsLairVariaSuit"));
            else snprintf(text, sizeof text, "%s", goals[g]);
            if (smz_goal_parse(text, &goal)) { printf("bad goal %s\n", text); bad++; continue; }
            memset(cleared, 0, sizeof cleared);
            smz_logic_route(&l, NULL, 0, cleared, &goal, &r);
            total++;
            /* replay: collect only the route's checks, sphere by sphere, and see the goal met */
            int items[400], ni = 0, ok = r.reached;
            for (int i = 0; i < r.n && ok; i++) {
                uint8_t in[512];
                int k = r.loc[i];
                smz_logic_reachable(&l, items, ni, in, 512);
                if (!in[k]) { ok = 0; printf("  seed %d %s: step %d (%s) not reachable in order\n", seed, text, i, smz3_locations[k].name); }
                int it = smz_logic_item_at(&l, k);
                if (it > 0 && ni < 400) items[ni++] = it;
            }
            /* the goal with only those items: route again from them must say "already" */
            if (ok && !r.whole) {
                static SmzRoute again;
                for (int i = 0; i < r.n; i++) cleared[r.loc[i]] = 1;
                smz_logic_route(&l, items, ni, cleared, &goal, &again);
                if (!again.reached || (!again.already && goal.kind != GOAL_LOC)) { ok = 0; printf("  seed %d %s: goal not met after the route (n=%d)\n", seed, text, again.n); }
            }
            printf("seed %d %-11s %s steps %3d spheres %2d%s\n", seed, text, ok ? "ok " : "BAD", r.n, r.n ? r.sphere[r.n - 1] : 0, r.whole ? " (whole)" : "");
            if (!ok) bad++;
        }
    }
    printf("%d routes, %d bad, %.1f s\n", total, bad, (double)(clock() - t0) / CLOCKS_PER_SEC);
    return bad != 0;
}
