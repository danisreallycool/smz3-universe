/* The game controller: which button does what while playing, kept in pad.cfg in the data folder. Directions are the D-pad and the left
 * stick; everything else can be remapped. A button code is an SDL_GameControllerButton, or PAD_AXIS_BASE + an SDL axis for the triggers. */
#ifndef PC_PAD_H
#define PC_PAD_H

#include <SDL.h>

enum { PA_B, PA_A, PA_Y, PA_X, PA_L, PA_R, PA_START, PA_SELECT, PA_TRACKER, PA_LEAVE, PA_FAST, PA_QSAVE, PA_QLOAD, PA_QPREV, PA_QNEXT, PA_REWIND, PA_PANELS, PA_COUNT };
#define PAD_AXIS_BASE 100

void pad_cfg_load(void);
void pad_cfg_save(void);
void pad_cfg_reset(void);
/* SNES B .. Select back to the positional defaults (SNES B on SDL's south button), as a mapping from the controller setup expects. */
void pad_snes_defaults(void);
int pad_code(int action);
void pad_set(int action, int code);
const char *pad_action_name(int action);
const char *pad_code_name(int code);
/* The help icon (pc_help.h's pad names) of an action's button, NULL for none. */
const char *pad_action_icon(int action);
/* The keyboard: the key of an SNES button (PA_B .. PA_SELECT), fast forward or rewind, kept in keys.cfg; SDLK_UNKNOWN when it has none
 * or for the other actions. */
int pad_keyed(int action);
SDL_Keycode pad_key(int action);
void pad_set_key(int action, SDL_Keycode k);
/* The name of an action's key ("-" for none), kept per action so several can be shown at once. */
const char *pad_key_label(int action);
/* What the game screen uses a key for (an SNES button or one of the fixed keys), NULL when it is free. */
const char *pad_key_use(SDL_Keycode k);
/* The action whose key k is, or -1. */
int pad_key_action(SDL_Keycode k);

/* True while the button or trigger of that code is held / the event is a press of it. */
int pad_held(SDL_GameController *c, int code);
/* The code a controller event presses (a button down, or a trigger crossing its threshold), -1 for any other event. */
int pad_event_code(const SDL_Event *e);
/* While hidden, a code held counts for nothing in pad_snes_bits: the buttons of a hotkey. */
void pad_hide(int code, int on);
/* The SNES joypad bits (PAD_* of pc_emu.h) for the buttons held now, including the D-pad and the left stick. */
int pad_snes_bits(SDL_GameController *c);
/* Directions held: bit 0 up, 1 down, 2 left, 3 right (D-pad or left stick). */
int pad_dirs(SDL_GameController *c);

/* Before SDL_Init: keeps the frontend's pad mappings out of SDL's hands, so the next call can change them. */
void pad_env_take(void);
/* Before opening the pad: makes the buttons of a handheld's built-in pad follow their printed letters. */
void pad_handheld_setup(void);
int pad_handheld_labels(void);
/* True on a handheld whose built-in buttons come as a virtual PlayStation pad: they carry Nintendo letters, by position. */
int pad_virtual_handheld(void);
/* The pad in use: the defaults fit the buttons it has (no R3: the tracker goes on L3). Before pad_cfg_load. */
void pad_set_device(SDL_GameController *c);
/* A pad with one stick and no R3 (the RG 40XXV): its stick is the tracker's button, so it does not move the map. */
int pad_one_stick(void);

#endif
