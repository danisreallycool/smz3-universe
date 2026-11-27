/* Which checks are in logic for a run: its seed is rebuilt from the settings JSON stored with the run, then asked what the
 * inventory read from the game can reach (the same call the Android tracker makes). */
#ifndef SMZ3_RUNLOGIC_H
#define SMZ3_RUNLOGIC_H

#include <stddef.h>
#include <stdint.h>
#include "smz3_generate.h"
#include "smz3_goal.h"

typedef struct {
    SmzSeed seed;
    int valid;
} SmzLogic;

/* Rebuilds the seed from a run's settings JSON. Returns 0, or -1 when the run cannot be followed (plando, no valid fill). The
 * generator needs a large stack: call from a thread with at least 32 MB. */
int smz_logic_build(SmzLogic *l, const char *settings_json);
/* The settings JSON fields the logic depends on, as the generator takes them. */
int smz_logic_settings(const char *settings_json, SmzSettings *s);
/* sizeof(SmzLogic), for callers that keep it opaque (C++ cannot include the generator's headers). */
size_t smz_logic_size(void);
/* The item type the seed placed at smz3_locations[j], -1 when unknown. */
int smz_logic_item_at(const SmzLogic *l, int j);
/* in_logic[i] (i over smz3_locations) is set for the checks reachable with these ItemType ids. Returns how many are. */
int smz_logic_reachable(const SmzLogic *l, const int *items, int n, uint8_t *in_logic, int cap);

/* A way to a daily challenge's goal from where the player is: the checks to collect, sphere by sphere, by the seed's logic.
 * items: the ItemType ids the player holds (as for smz_logic_reachable); cleared[k] (k over smz3_locations): checks done.
 * Only checks whose item is needed are kept (each one tested by leaving it out). A goal the logic can't test (reaching
 * Tourian, an area, a dungeon not in the table) gives the way to every check that holds an item the seed needs: whole = 1. */
#define SMZ_ROUTE_MAX 200
typedef struct {
    int n;
    int loc[SMZ_ROUTE_MAX];         /* index over smz3_locations, in the order to collect them */
    uint8_t sphere[SMZ_ROUTE_MAX];  /* 1: reachable now, 2: once sphere 1 is collected, ... */
    int goal_loc;                   /* GOAL_LOC: the goal's check (also the route's last step), else -1 */
    int reached;                    /* 1: the goal can be reached; 0: not in logic from here */
    int already;                    /* 1: reachable with what the player has (n is 0, or only the goal check) */
    int whole;
} SmzRoute;
/* 0, or -1 when the seed could not be rebuilt. Slow (each needed check is tested): call from a thread. */
int smz_logic_route(const SmzLogic *l, const int *items, int n, const uint8_t *cleared, const SmzGoal *goal, SmzRoute *out);

#endif
