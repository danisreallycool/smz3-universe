/* The "your run added to a world goal" notice: the month's goals from /api/goals, compared with the run's counters after
 * each tick. A goal one run adds 1 to (a boss, a finished run) is noticed at every +1; a counted one (enemies, rupees,
 * items) each time the run adds another of the goal's minimum, and never past what the server takes from one run. */
#ifndef SMZ3_WGNOTICE_H
#define SMZ3_WGNOTICE_H

#include "smz3_counters.h"

#define SMZ_WG_MAX 8

typedef struct {
    char title[48], sprite[40];   /* sprite as the server names it ("boss/kraid") */
    int counter;                  /* SMC_* index */
    long long target, total;      /* the world's count when the goals were read */
    unsigned step, per_run;       /* noticed every step; a run adds at most per_run (0: no cap) */
    uint32_t at_read, shown;      /* the run's count when the goals were read / at the last notice */
} SmzWgGoal;

typedef struct {
    SmzWgGoal g[SMZ_WG_MAX];
    int n, primed;
} SmzWgNotice;

typedef struct {
    char title[48], sprite[40];
    unsigned added;               /* what this notice adds: 1, or the goal's step */
    long long total, target;      /* the world's count with this run's part */
} SmzWgEvent;

/* The goals from an /api/goals answer; NULL or a failed read leaves none. The next smz_wg_check only takes the counts as they are. */
void smz_wg_load(SmzWgNotice *w, const char *json);
/* After a counters tick: 1 and *ev when a goal went up by a notice's worth since the last call (one per call). */
int smz_wg_check(SmzWgNotice *w, const SmzCounters *c, SmzWgEvent *ev);

#endif
