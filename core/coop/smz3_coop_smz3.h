/* SMZ3 in co-op (docs/coop/S4_SM_SHARING.md §1.2), for smz3_coop.c: partner items of both games go through the combo
 * ROM's receive queue in save RAM; their location flags are set once the ROM has given them, while their game runs. */
#ifndef SMZ3_COOP_SMZ3_H
#define SMZ3_COOP_SMZ3_H

#include "smz3_coop.h"
#include "smz3_state.h"

/* Location j's item in the combo's numbering, dungeon items made specific; -1 none or a small key (those go by counts) */
int smz_coop_smz3_item(const SmzCoop *c, int j);
const char *smz_coop_smz3_item_name(int item);
/* Writes the waiting gives into the queue and marks the flags of the entries the ROM has given; game is the one running. */
void smz_coop_smz3_queue(SmzCoop *c, const uint8_t *w, size_t wl, smz3_game game);
/* ALttP location j's flag: offset into the $7EF000 save block and its bit; -1 when j is not an ALttP location */
int smz_coop_z3_loc_flag(int j, int *bit);

#endif
