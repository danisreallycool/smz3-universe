/* The co-op fast channel's messages (docs/PLAN_COOP_OVERLAY.md §1.1), host side, for every frontend. Each host keeps
 * /api/coop/ws open: it sends smz_pose_mine's message every SMZ_POSE_MS and hands each message the relay brings (the
 * sender's seat in front) to smz_fast_in. A host that draws partners itself does it with smz3_coop_draw.h; one that
 * does not yet calls smz_pose_apply after every frame, which feeds the ROM's puppet (tools/coop/puppet.asm, one partner
 * a frame, in the local player's colours). */
#ifndef SMZ3_COOP_POSE_H
#define SMZ3_COOP_POSE_H

#include <stddef.h>
#include <stdint.h>

/* Message kinds: the first byte of every message. */
enum { SMZ_FAST_POSE = 1, SMZ_FAST_OBJECTS = 2, SMZ_FAST_CELLS = 3, SMZ_FAST_TORCHES = 4, SMZ_FAST_SOUND = 5 };

/* A pose: where Link is, what he wears, the 16 tile sources the game uploads for Link and his gear this frame
 * (dma_source_addr_0-15: bank $10 addresses into Link's sheet for 0-5, work RAM addresses for 6-15) and the OAM
 * entries Link drew (Link's run at $0352), each relative to Link on screen: dx, dy, char, attributes, size bit. */
enum {
    SMZ_POSE_KIND = 0, SMZ_POSE_X = 1, SMZ_POSE_Y = 3, SMZ_POSE_LAYER = 5, SMZ_POSE_INDOORS = 6, SMZ_POSE_WHERE = 7,
    SMZ_POSE_DARK = 9, SMZ_POSE_SHOWN = 10, SMZ_POSE_MAIL = 11, SMZ_POSE_GLOVES = 12, SMZ_POSE_SWORD = 13,
    SMZ_POSE_SHIELD = 14, SMZ_POSE_BUNNY = 15, SMZ_POSE_FRAME = 16, SMZ_POSE_SRC = 18, SMZ_POSE_COUNT = 50,
    SMZ_POSE_ENTRIES = 51, SMZ_POSE_N = 12,
    SMZ_POSE_MAX = SMZ_POSE_ENTRIES + 5 * SMZ_POSE_N,
    SMZ_FAST_MAX = 124,   /* the relay's MAX_MSG */
    SMZ_POSE_MS = 50, SMZ_POSE_STALE_MS = 1000
};

/* Objects (kind 2): the OAM entries the player's ancillae drew this frame (tools/coop/ancilla_oam.asm marks them),
 * with the camera they were drawn with: camera x, y, how many, then each entry: x (low 8 bits), y, char, attributes,
 * high bits (bit 0 x's 9th bit, bit 1 size). The item held up on an item get is left out: its tiles are each game's own. */
enum { SMZ_OBJS_CAMX = 1, SMZ_OBJS_CAMY = 3, SMZ_OBJS_COUNT = 5, SMZ_OBJS_ENTRIES = 6, SMZ_OBJS_N = 23, SMZ_OBJS_STALE_MS = 150 };
/* Sounds (kind 5): how many, then (port, id) pairs: port 2 is $012E, port 3 $012F, the id without its pan bits. */
enum { SMZ_SFX_N = 8 };

typedef struct {
    uint8_t of[4][SMZ_POSE_MAX];
    int len[4];
    uint32_t at[4];   /* when each seat's latest came, 0 for none */
    int px[4], py[4]; /* its position before the latest, which the drawing glides from */
    uint32_t pat[4];  /* when that one came */
    int turn;         /* the ROM puppet: the partner drawn last frame */
    /* the other kinds, the latest of each per seat, for smz3_coop.c and smz3_coop_draw.c */
    uint8_t objs[4][SMZ_FAST_MAX];
    int objs_len[4];
    uint32_t objs_at[4];
    uint8_t sfx[4][SMZ_SFX_N][3];   /* each seat's sounds to play here: port, id, frames waited */
    int sfx_n[4];
    uint8_t echo[SMZ_SFX_N][3];     /* the sounds this host played for partners (port, byte, age): not sent back */
    int echo_n;
    int sfx_off;                    /* the player turned partner sounds off */
} SmzPoses;

void smz_pose_reset(SmzPoses *p);
/* This player's pose, from the work RAM after a frame; returns its length (0 when the RAM is too short). */
int smz_pose_mine(const uint8_t *wram, size_t len, uint8_t out[SMZ_POSE_MAX]);
/* A message from the relay: seat byte, then the message. Returns its kind (0 when it was not taken). */
int smz_fast_in(SmzPoses *p, const uint8_t *msg, int len, uint32_t now_ms);
/* This player's objects message from the work RAM after a frame: its length, SMZ_OBJS_ENTRIES when there are none. */
int smz_objs_mine(const uint8_t *wram, size_t len, uint8_t out[SMZ_FAST_MAX]);
/* Tells the ROM's objects hook whether to mark the ancillae's entries next frame: only while a partner is near. */
void smz_objs_gate(const SmzPoses *p, uint8_t *wram, size_t len, int my_seat, uint32_t now_ms);
/* After every frame: empties the ROM's sound ring ($7F7AD0) and adds the player's own sounds to the kind 5 message being
 * gathered in msg (msg_len 0 starts one). Returns its new length, 0 while it holds none. */
int smz_sfx_mine(SmzPoses *p, uint8_t *wram, size_t len, uint8_t msg[SMZ_FAST_MAX], int msg_len);
/* After every frame: the near partners' sounds go into $012E / $012F, panned by where the partner stands. */
void smz_sfx_play(SmzPoses *p, uint8_t *wram, size_t len, int my_seat, uint32_t now_ms);
/* Whether seat s has a fresh pose shown in the place this work RAM's Link is in. */
int smz_pose_near(const SmzPoses *p, int s, const uint8_t *wram, uint32_t now_ms);
/* The seat's position now, gliding from the message before to the latest over the gap between them. */
void smz_pose_at(const SmzPoses *p, int s, uint32_t now_ms, int *x, int *y);
/* The ROM puppet's block in work RAM ($7F7700), one partner a frame. */
void smz_pose_apply(SmzPoses *p, uint8_t *wram, size_t len, int my_seat, uint32_t now_ms);

#endif
