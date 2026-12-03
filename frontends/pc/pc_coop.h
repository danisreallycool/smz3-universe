#ifndef PC_COOP_H
#define PC_COOP_H
/* smz3 coop-ping: round trips through the co-op relay (docs/PLAN_COOP.md, spike S1) */
int cmd_coop_ping(int argc, char **argv);

/* A co-op run (core/coop/smz3_coop.h) between the game loop and the room's poll thread (pc_race.c), behind one lock. */
#include <stddef.h>
#include <stdint.h>
#include "smz3_tracker.h"
void coop_begin(const uint8_t *rom, size_t len, const char *room);   /* the run's ROM, copied (a partner's item is read from it), and the room code for the fast channel */
void coop_end(void);
void coop_set_sram(uint8_t *sram, size_t len);   /* the run's save RAM, before each coop_frame */
int coop_on(void);
void coop_frame(uint8_t *wram, size_t len, const SmzTracker *t);   /* after every emulated frame */
/* The poll's co-op fields (esince, events, where) without braces; count: the events in it, for coop_poll_done. */
void coop_poll_fields(char *out, size_t cap, int *count);
void coop_poll_done(int count, const char *answer);   /* a poll the server answered (200) */
int coop_notice(char *out, size_t cap, const char **icon);
/* A co-op run's players for the RUN tab ("Ana (you), Bob"): how many, 0 when no co-op run is on. */
int coop_players(char *out, size_t cap);   /* icon: the found item's picture, NULL for none */
#include "smz3_coop.h"
int coop_rows(SmzCoopRow out[4]);   /* the RUN tab's co-op rows (smz_coop_rows): how many, 0 when no co-op run is on */
/* The partners the last poll placed (in the room, not away): their seats, names' first letters and smz_coop_where's
 * numbers; returns how many. */
int coop_partners(int seat[3], char letter[3], int where[3][5]);   /* 1 with the newest "Player N found X" not shown yet */
/* Marks a spot of the tracker map (half-size map pixels) for the room; at most one a second. */
void coop_ping(int x, int y);
/* The marks shown now (each seat's last, for PING_MS after it came): seats, spots and age in ms; returns how many. */
#define COOP_PING_MS 10000
int coop_pings(int seat[4], int x[4], int y[4], int age[4]);
/* This player's tunic colour (0 for the sprite's own, else 0x8000 | BGR555), whether their name shows over them, and
 * whether the partners' names and sounds come through here. */
void coop_set_look(int tunic, int label, int names, int sounds);
/* On the poll's thread after each poll: sends and fetches the Link blocks (POST and GET /api/coop/sprite). Blocks. */
void coop_sprites(void);
/* Draws the partners into the picture (w x h XRGB8888) the last frame made, before it is shown. */
void coop_draw(uint32_t *pic, int w, int h);
#endif
