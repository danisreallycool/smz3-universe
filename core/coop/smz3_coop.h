/* Online co-op, client side (docs/PLAN_COOP.md; byte rules in docs/coop/S2_ALTTP_SHARING.md and S4_SM_SHARING.md), for
 * A Link to the Past alone, Super Metroid alone and SMZ3. Each frame the host calls smz_coop_frame with the work RAM; once a second it sends the events
 * smz_coop_events_json writes to /api/coop/poll and hands the answer to smz_coop_take_json.
 * Locations travel as checks: a partner's check gives its item through z3_rom_coop_hooks (the ROM's own
 * Link_ReceiveItem) and sets the location's flag. Room, overworld and progress bits travel as OR, small keys as counts the
 * server keeps, rupees as deltas when the room shares them. Nothing is written outside the safe moment (S2 §3). */
#ifndef SMZ3_COOP_H
#define SMZ3_COOP_H

#include <stddef.h>
#include <stdint.h>
#include "smz3_tracker.h"

#define SMZ_COOP_BLOCK 0x500
#define SMZ_COOP_SM_BLOCK 0x150   /* Super Metroid: the save slot image $7ED7C0 up to the map stations (S4 §3) */
#define SMZ_COOP_KEYS 15
#define SMZ_COOP_GIVE 64
#define SMZ_COOP_OUT 256

enum { SMZ_COOP_LOC = 1, SMZ_COOP_FLAG, SMZ_COOP_KEY, SMZ_COOP_RUP, SMZ_COOP_MFLAG, SMZ_COOP_PING, SMZ_COOP_DIE };

typedef struct { int kind, a, b; char cause[24]; } SmzCoopEvent;

typedef struct {
    int on, seat, rupees_shared;
    int sm;                                  /* Super Metroid alone (docs/coop/S4_SM_SHARING.md) */
    int smz3;                                /* SMZ3: items of both games through the combo's queue (S4 §1.2) */
    uint8_t *sram;                           /* the run's save RAM (the receive queues live there) */
    size_t sram_len;
    uint8_t sm_room[SMZ_COOP_SM_BLOCK], sm_base[SMZ_COOP_SM_BLOCK];
    uint8_t sm_locs[0x40];                   /* SMZ3: Super Metroid location bits to set ($7ED870), written while SM runs */
    const uint8_t *rom;                      /* the running ROM: the item at a partner's location is read from it */
    size_t rom_len;
    uint8_t known[SMZ_TRK_MAX_LOCS];         /* in the room's set of checks: ours, or given by a partner */
    uint8_t room[SMZ_COOP_BLOCK];            /* the room's merged OR bits */
    uint8_t base[SMZ_COOP_BLOCK];            /* our shared bits as last read or written */
    int give[SMZ_COOP_GIVE], give_loc[SMZ_COOP_GIVE], give_seat[SMZ_COOP_GIVE], ngive;   /* items waiting, their locations, who found them */
    int settle;                              /* frames in a row at the safe moment */
    int key_room[SMZ_COOP_KEYS], key_new[SMZ_COOP_KEYS];   /* the server's counts, and which are not written yet */
    int key_base[SMZ_COOP_KEYS], have_keys;
    int rup_base, have_rup, rup_in;          /* rupee deltas from the others not written yet */
    int frame;
    const uint8_t *cleared;                  /* the tracker's, from the last frame */
    long long since;                         /* the server log's last seq taken (the poll's esince) */
    SmzCoopEvent out[SMZ_COOP_OUT];
    int nout;
    char names[4][24];                       /* each seat's player name, from the poll's room */
    int in_room[4], away[4];                 /* each seat is in the room (has not left), and is away (game closed) */
    int where[4][5], where_on[4];            /* each seat's smz_coop_where from the poll, and whether it is in and not away */
    int ow_spot[4][3];                       /* each seat's last place outdoors: x, y, dark world + 1 (0: none yet) */
    char notice[96];                         /* the latest "Name found ..." line; notice_seq goes up with each */
    int notice_seq;
    const char *notice_icon;                 /* the found item's tracker picture ("hookshot.png"), NULL for none */
    int noticed_where, noticed_bits;         /* the room a "partner opened something here" line was for, and its bits */
    uint8_t ow_snap[0x2000];                 /* the map16 tilemap before an area event's overlay was drawn live */
    int key_room_at, key_got_bits, key_spent_bits, key_prev402, key_prev400;   /* what the room marked since the last scan: a key's cause */
    int dead;                /* Link is in the game over module ($10 = 12): a death goes out once as it starts */
    int ping_x[4], ping_y[4], ping_seq[4];   /* each seat's last mark on the tracker map (half-size map pixels); seq goes up with each */
    int tunic[4], label[4];                  /* each seat's tunic (0: the sprite's own, else 0x8000 | BGR555) and name label */
    char sprite[4][20];                      /* each seat's Link block hash ("" for original Link): GET /api/coop/sprite when it changes */
    int share_none;                          /* the room shares nothing (race mode): players only see each other */
    int my_tunic, my_label;                  /* this player's, sent with every poll (smz_coop_me_json) */
    int my_ow[3];                            /* indoors, where this player went in from the overworld: x, y, dark + 1 (0: unknown) */
} SmzCoop;

void smz_coop_reset(SmzCoop *c, int seat, int rupees_shared, const uint8_t *rom, size_t rom_len);
/* The room's players for the tracker's RUN tab: their online names by seat, with "you", "away" and, in A Link to the
 * Past, the tunic colour after them ("Ana (you, Red), Bob, Cid (away, Teal)"); returns how many. */
int smz_coop_players(const SmzCoop *c, char *out, size_t cap);
/* A player of the room as the RUN tab's co-op rows show them: tunic as smz_tunic_value has it (0 outside A Link to the
 * Past alone), zone where they are ("Kakariko", "Eastern Palace", "Link's House (inside)", "Maridia"; "" when unknown). */
typedef struct { int seat, me, away, tunic; char name[24], zone[48]; } SmzCoopRow;
/* The room's players in seat order, this one included; my_where is this player's smz_coop_where, poses the partners'
 * latest poses (smz3_coop_pose.h: where an indoor partner went in), or NULL. Returns how many. */
struct SmzPosesTag;
int smz_coop_rows(const SmzCoop *c, const int my_where[5], const struct SmzPosesTag *poses, SmzCoopRow out[4]);

/* The tracker's picture of an ALttP item ("hookshot.png", the inventory icon names), NULL for none. */
const char *smz_coop_z3_item_icon(int item);
/* The run's save RAM (Super Metroid's receive queue lives there); hosts whose emulator sizes it late call it every frame. */
void smz_coop_set_sram(SmzCoop *c, uint8_t *sram, size_t len);
/* Every frame while the run plays, after the emulator ran it. t is the run's tracker (its cleared locations). */
void smz_coop_frame(SmzCoop *c, uint8_t *wram, size_t wram_len, const SmzTracker *t);
/* The events waiting to be sent, as a JSON array (the first 64; count says how many). Returns its length, -1 if it does not
 * fit. Once the poll carrying them got an answer, smz_coop_sent drops them; a failed poll sends them again. */
int smz_coop_events_json(const SmzCoop *c, char *out, size_t cap, int *count);
void smz_coop_sent(SmzCoop *c, int count);
/* Takes a poll answer: the others' events, or the room's state after a reconnect, its seq for the next esince, and the seat. */
void smz_coop_take_json(SmzCoop *c, const char *answer);
/* The poll's "me" field for this player's tunic and label, with a comma in front; returns its length. */
int smz_coop_me_json(const SmzCoop *c, char *out, size_t cap);
/* Marks a spot of the tracker map (half-size map pixels) for the room; it shows as this seat's ping here too. */
void smz_coop_ping(SmzCoop *c, int x, int y);
/* Where the player is, for the others' coarse marker: game 1 ALttP (bit 0 dark world, bit 1 indoors, bits 2+ dungeon + 1 from $040C; area or room) or 2 Super Metroid
 * (area, room), x, y. In SMZ3 the game is the one the last smz_coop_frame saw running. */
void smz_coop_where(const uint8_t *wram, size_t wram_len, int out[5]);

/* tools/coop/gen_z3_locmap.py: per smz3_locations entry, the item byte's ROM offset in an ALttP seed and the dungeon's
 * small key counter (both -1 when none). */
extern const int32_t smz_coop_z3_item_addr[];
extern const int8_t smz_coop_z3_dungeon[];
extern const unsigned smz_coop_z3_map_count;
/* tools/coop/gen_smz3_locmap.py: per smz3_locations entry, its SMZ3 location id (the row of the item table at 0x386000);
 * per dungeon of smz_coop_z3_dungeon, the ids of its map, compass and big key (0: none). */
extern const int16_t smz_coop_smz3_loc_id[];
extern const uint8_t smz_coop_smz3_ditems[14][3];
extern const unsigned smz_coop_smz3_map_count;

#endif
