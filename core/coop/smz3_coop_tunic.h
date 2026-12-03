#ifndef SMZ3_COOP_TUNIC_H
#define SMZ3_COOP_TUNIC_H

/* The tunic colours a player can pick (index 0: the sprite's own), as the room's tunic value (0 or 0x8000 | BGR555). */
#define SMZ_TUNICS 16
extern const char *const SMZ_TUNIC_NAMES[SMZ_TUNICS];
int smz_tunic_value(int index);
/* The name of a room tunic value, NULL for the sprite's own or one not in the list. */
const char *smz_tunic_name(int value);

#endif
