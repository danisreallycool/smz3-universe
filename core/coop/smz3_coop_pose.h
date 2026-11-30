/* The co-op partners' puppets (docs/coop/S3_PUPPET_B.md), host side, for every frontend. Each host keeps the fast
 * channel (/api/coop/ws) open: it sends smz_pose_mine's message every SMZ_POSE_MS and hands each message the relay
 * brings (the sender's seat in front) to smz_pose_in. After every emulated frame smz_pose_apply fills the puppet's block
 * in work RAM (tools/coop/puppet.asm). The ROM draws one puppet a frame, so with several partners in the same room or
 * area they take turns, one frame each, the way the game flickers its own sprites when there are too many. */
#ifndef SMZ3_COOP_POSE_H
#define SMZ3_COOP_POSE_H

#include <stddef.h>
#include <stdint.h>

/* A message: x, y (words), layer, body frame (word), indoors, room or area (word), dark world, shown; then the work RAM
 * rows of the sword's and the shield's tiles (4 words, $0AC0-$0AC7) and the entries Link drew besides his body (sword,
 * shield, shadow: a count, then x and y from Link, char, attributes, size bits each, bit 7 set when drawn behind). */
enum { SMZ_POSE_LEN = 12, SMZ_POSE_GEAR = 8, SMZ_POSE_MAX = SMZ_POSE_LEN + 9 + 5 * SMZ_POSE_GEAR,
       SMZ_POSE_MS = 50, SMZ_POSE_STALE_MS = 1000 };

typedef struct {
    uint8_t of[4][SMZ_POSE_MAX];
    int len[4];
    uint32_t at[4];   /* when each seat's latest came, 0 for none */
    int px[4], py[4]; /* its position before the latest, which the puppet glides from */
    uint32_t pat[4];  /* when that one came */
    int turn;         /* the partner drawn last frame, for the turns */
} SmzPoses;

void smz_pose_reset(SmzPoses *p);
/* This player's message, from the work RAM after a frame; returns its length (0 when the RAM is too short). */
int smz_pose_mine(const uint8_t *wram, size_t len, uint8_t out[SMZ_POSE_MAX]);
/* A message from the relay: seat byte, then the message. */
void smz_pose_in(SmzPoses *p, const uint8_t *msg, int len, uint32_t now_ms);
/* The puppet's block for this frame: the next partner in the same room or area, or none. */
void smz_pose_apply(SmzPoses *p, uint8_t *wram, size_t len, int my_seat, uint32_t now_ms);

#endif
