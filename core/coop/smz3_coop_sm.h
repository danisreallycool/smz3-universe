/* Super Metroid alone in co-op (docs/coop/S4_SM_SHARING.md), for smz3_coop.c: partner items go through the base patch's
 * receive queue in save RAM, location bits are set once the ROM has given them, events, bosses, doors and map stations
 * travel as OR bits of the $7ED7C0 slot image. */
#ifndef SMZ3_COOP_SM_H
#define SMZ3_COOP_SM_H

#include "smz3_coop.h"

int smz_coop_sm_or_mask(int o);
/* Location j's item in the queue's numbering (0-20), read from the running ROM; -1 none */
int smz_coop_sm_item(const SmzCoop *c, int j);
const char *smz_coop_sm_item_name(int item);
/* Location j's bit: offset into the slot image and mask; -1 when j is not a Super Metroid location */
int smz_coop_sm_loc_flag(int j, int *bit);
void smz_coop_sm_scan(SmzCoop *c, const uint8_t *w, const SmzTracker *t);
void smz_coop_sm_apply(SmzCoop *c, uint8_t *w);
/* The OR bits and SMZ3's given location bits only, without the SM-alone queue */
void smz_coop_sm_apply_flags(SmzCoop *c, uint8_t *w);
/* Location id's item PLM is alive in this room: touching it would give the item again (S4 §0.5) */
int smz_coop_sm_plm_live(const uint8_t *w, int id);
int smz_coop_sm_safe(const uint8_t *w);
void smz_coop_sm_where(const uint8_t *w, int out[5]);

#endif
