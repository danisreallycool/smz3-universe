/* The controller setup: a full-screen guide that asks for each SNES button in turn. A pad is read as a raw SDL joystick, so
 * one with no SDL mapping works too: its answers become a mapping, kept in padmap.cfg. The keyboard path sets keys.cfg. */
#ifndef PC_PADWIZ_H
#define PC_PADWIZ_H

#include <SDL.h>

typedef struct {
    void (*use)(int device_index);   /* the pad just set up is a game controller now: open it as the one in use */
    void (*closed)(void);            /* finished, skipped or cancelled */
} PadWizHooks;

void padwiz_init(const PadWizHooks *hooks);
/* Adds every mapping kept in padmap.cfg; call before the pads are opened. */
void padwiz_load_mappings(void);
int padwiz_active(void);
void padwiz_open(void);
/* Takes keys, joystick and controller events while open; returns 1 when the event was used. */
int padwiz_event(const SDL_Event *e);
/* A left click at x, y of the 320 x 240 area. */
void padwiz_click(int x, int y);
/* Draws in a 320 x 240 area scaled by k at (ox, oy). */
void padwiz_draw(float k, float ox, float oy);

#endif
