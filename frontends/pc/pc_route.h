/* The Map Rando route of the run being played (smz3_route.h), shared by the tracker window and the one-window overlay. */
#ifndef PC_ROUTE_H
#define PC_ROUTE_H

#include "smz3_route.h"
#include "smz3_run.h"

void route_open(int slot, const SmzRun *run);
/* NULL when the run is not a Map Rando one. */
SmzRoute *route_get(void);
void route_reveal(const uint8_t *wram, size_t wram_len);
void route_rooms(void);
/* A race or a daily: never the route. */
void route_ranked(void);

#endif
