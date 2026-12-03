#ifndef SMZ3_COOP_TUNIC_H
#define SMZ3_COOP_TUNIC_H

/* The tunic colours a player can pick (index 0: the sprite's own), as the room's tunic value (0 or 0x8000 | BGR555). */
#define SMZ_TUNICS 16
extern const char *const SMZ_TUNIC_NAMES[SMZ_TUNICS];
int smz_tunic_value(int index);
/* The name of a room tunic value, NULL for the sprite's own or one not in the list. */
const char *smz_tunic_name(int value);
/* Puts the tunic colour over the entries of a mail palette (out[1..15]) that change with the mail in pal's three mails
 * (pal: 3 x 15 BGR555 colours, as in a Link block): the brightest gets the colour, the others darker shades of it. */
void smz_tunic_recolour(const uint8_t *pal, uint16_t out[16], int tunic);
/* A Link sprite's preview (.pv bytes, see smz3_preview.h) in a tunic colour, in place; nothing for a sprite not in the
 * list (core/coop/smz3_coop_mails.h) or tunic 0. */
void smz_tunic_preview(const char *sprite, uint8_t *pv, size_t len, int tunic);
/* The picture of a "swatch/<tunic in hex>" key: one pixel of that colour as .pv bytes. Returns 0 for another key. */
int smz_tunic_swatch(const char *key, uint8_t pv[6]);

#endif
