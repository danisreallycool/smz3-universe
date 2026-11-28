/* The tracker's ROUTE tab for a Map Rando run: the logic steps of the seed (each with the item kinds first found in it,
 * their area and room), which ones the player has done, and how many of the rest the run lets them see. Every frontend
 * draws the lines smz_route_lines gives and saves smz_route_save's text beside the run. */
#ifndef SMZ3_ROUTE_H
#define SMZ3_ROUTE_H

#include <stddef.h>
#include <stdint.h>

#define SMZ_ROUTE_STEPS 48
#define SMZ_ROUTE_ITEMS 80
#define SMZ_ROUTE_JSON 6144

enum { SMZ_ROUTE_ALL, SMZ_ROUTE_LIMITED, SMZ_ROUTE_OFF, SMZ_ROUTE_RANKED, SMZ_ROUTE_NONE };   /* NONE: the seed has no route */

typedef struct { char item[16], area[24], room[48]; } SmzRouteItem;

typedef struct {
    int mode, total, used, shown, no_rooms;   /* shown: steps before it can be seen; used: helps spent on them */
    int steps, count;
    unsigned char first[SMZ_ROUTE_STEPS + 1];   /* step s holds items first[s] .. first[s + 1] - 1 */
    SmzRouteItem item[SMZ_ROUTE_ITEMS];
    char json[SMZ_ROUTE_JSON];
} SmzRoute;

enum { SMZ_RL_HEAD, SMZ_RL_NOTE, SMZ_RL_DONE, SMZ_RL_NEXT, SMZ_RL_LATER, SMZ_RL_ITEM, SMZ_RL_HIDDEN, SMZ_RL_KEYS };

/* HEAD: left "Map Rando route", right "Step 3 of 9". NOTE: left a line of text. DONE: step, left its items.
 * NEXT / LATER: step, then its ITEM lines (left the item, right "Area, Room" or "" with rooms hidden; area and room
 * apart for a frontend that splits them). HIDDEN: left "Steps 4 to 9 hidden". KEYS: left the A action ("" when none),
 * right the Y action. */
typedef struct { int kind, step; char left[64], right[80], area[24], room[48]; } SmzRouteLine;

/* The file a new run starts with, from smz_sm_maprando_route's JSON ("" gives a run without route). */
int smz_route_text(char *out, size_t cap, const char *route_json);
/* file: the run's route file (NULL when missing); settings: the run's settings JSON; online: a race, a daily or any
 * run with a ladder, which never shows the route. */
void smz_route_load(SmzRoute *r, const char *file, const char *settings, int online);
int smz_route_save(const SmzRoute *r, char *out, size_t cap);

int smz_route_lines(const SmzRoute *r, const uint8_t *wram, size_t wram_len, SmzRouteLine *out, int cap);
/* A: one more step seen (a help spent in a limited run); 1 when it changed and the file should be saved. */
int smz_route_reveal(SmzRoute *r, const uint8_t *wram, size_t wram_len);
/* Y: items only, or items with their rooms. */
void smz_route_toggle_rooms(SmzRoute *r);
/* Whether the A action can do anything now. */
int smz_route_can_reveal(const SmzRoute *r, const uint8_t *wram, size_t wram_len);

#endif
