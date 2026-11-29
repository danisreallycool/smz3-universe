#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pc_gfx.h"
#include "pc_pad.h"
#include "pc_padwiz.h"
#include "pc_shortcuts.h"
#include "pc_store.h"
#include "smz3_shortcuts.h"

enum { W_OFF, W_INTRO, W_PAD, W_KEYS, W_DONE };
#define STEPS 12
#define KEY_FIRST 4   /* the keyboard skips the D-pad: the arrows are fixed */
#define SELECT_STEP 10
#define MAX_JS 8

static const char *const NAME[STEPS] = {"D-pad Up", "D-pad Down", "D-pad Left", "D-pad Right", "B", "A", "Y", "X", "L", "R", "Select", "Start"};
/* SNES B is SDL's south button "a", and so on by position: pad.cfg's defaults then land each SNES letter right */
static const char *const FIELD[STEPS] = {"dpup", "dpdown", "dpleft", "dpright", "a", "b", "x", "y", "leftshoulder", "rightshoulder", "back", "start"};
static const int KEY_ACT[STEPS - KEY_FIRST] = {PA_B, PA_A, PA_Y, PA_X, PA_L, PA_R, PA_SELECT, PA_START};

static PadWizHooks hk;
static int mode, step;
static char got[STEPS][12], msg[96];
static SDL_Keycode kgot[STEPS];
static SDL_JoystickID dev = -1;
static SDL_Joystick *opened[MAX_JS];
static Sint16 rest[16];
static Uint32 opened_at, done_at, started_at;

void padwiz_init(const PadWizHooks *hooks) { hk = *hooks; }
int padwiz_active(void) { return mode != W_OFF; }

void padwiz_load_mappings(void)
{
    size_t n;
    char *t = (char *)store_read(store_path("padmap.cfg"), &n);
    if (!t) return;
    t = realloc(t, n + 1);
    t[n] = 0;
    for (char *line = strtok(t, "\r\n"); line; line = strtok(NULL, "\r\n")) if (line[0]) SDL_GameControllerAddMapping(line);
    free(t);
}

/* padmap.cfg keeps one line per GUID: a pad set up again replaces its line */
static void save_mapping(const char *guid, const char *line)
{
    size_t n, gl = strlen(guid);
    char *t = (char *)store_read(store_path("padmap.cfg"), &n), *out = malloc((t ? n : 0) + strlen(line) + 2);
    size_t len = 0;
    if (t) {
        t = realloc(t, n + 1);
        t[n] = 0;
        for (char *l = strtok(t, "\r\n"); l; l = strtok(NULL, "\r\n"))
            if (l[0] && !(strncmp(l, guid, gl) == 0 && l[gl] == ',')) len += (size_t)sprintf(out + len, "%s\n", l);
        free(t);
    }
    len += (size_t)sprintf(out + len, "%s\n", line);
    store_write(store_path("padmap.cfg"), out, len);
    free(out);
}

static void open_js(int index)
{
    SDL_JoystickID id = SDL_JoystickGetDeviceInstanceID(index);
    int free_at = -1;
    for (int i = 0; i < MAX_JS; i++) {
        if (opened[i] && SDL_JoystickInstanceID(opened[i]) == id) return;
        if (!opened[i] && free_at < 0) free_at = i;
    }
    if (free_at >= 0) opened[free_at] = SDL_JoystickOpen(index);
}

static void close_all(void)
{
    for (int i = 0; i < MAX_JS; i++) if (opened[i]) { SDL_JoystickClose(opened[i]); opened[i] = NULL; }
}

void padwiz_open(void)
{
    mode = W_INTRO;
    msg[0] = 0;
    dev = -1;
    opened_at = SDL_GetTicks();
    for (int i = 0; i < SDL_NumJoysticks(); i++) open_js(i);
}

static void close_wiz(void)
{
    mode = W_OFF;
    close_all();
    if (hk.closed) hk.closed();
}

static void take_rest(void)
{
    SDL_Joystick *js = SDL_JoystickFromInstanceID(dev);
    int n = js ? SDL_JoystickNumAxes(js) : 0;
    for (int a = 0; a < 16; a++) rest[a] = a < n ? SDL_JoystickGetAxis(js, a) : 0;
}

static void finish_pad(void)
{
    SDL_Joystick *js = SDL_JoystickFromInstanceID(dev);
    if (!js) { mode = W_INTRO; snprintf(msg, sizeof msg, "The controller was unplugged"); return; }
    char guid[33], name[64], line[512];
    SDL_JoystickGetGUIDString(SDL_JoystickGetGUID(js), guid, sizeof guid);
    snprintf(name, sizeof name, "%s", SDL_JoystickName(js) ? SDL_JoystickName(js) : "Controller");
    for (char *c = name; *c; c++) if (*c == ',') *c = ' ';
    int len = snprintf(line, sizeof line, "%s,%s,", guid, name);
    for (int i = 0; i < STEPS; i++) if (got[i][0]) len += snprintf(line + len, sizeof line - (size_t)len, "%s:%s,", FIELD[i], got[i]);
    if (SDL_GameControllerAddMapping(line) < 0) { snprintf(msg, sizeof msg, "SDL refused the mapping: %.60s", SDL_GetError()); step = STEPS - 1; return; }
    save_mapping(guid, line);
    pad_snes_defaults();
    pad_cfg_save();
    for (int i = 0; i < SDL_NumJoysticks(); i++)
        if (SDL_JoystickGetDeviceInstanceID(i) == dev) { if (hk.use) hk.use(i); break; }
    mode = W_DONE;
    done_at = SDL_GetTicks();
}

/* The new keys; an action outside the eight that held one of them gets an old SNES key nobody took, or none. */
static void finish_keys(void)
{
    SDL_Keycode fin[8], freed[8];
    int nf = 0;
    for (int i = 0; i < 8; i++) fin[i] = kgot[KEY_FIRST + i];
    for (int i = 0; i < 8; i++) {
        if (fin[i] != SDLK_UNKNOWN) continue;   /* skipped: keeps its key unless another button took it */
        fin[i] = pad_key(KEY_ACT[i]);
        for (int j = 0; j < 8; j++) if (j != i && kgot[KEY_FIRST + j] == fin[i]) fin[i] = SDLK_UNKNOWN;
    }
    for (int i = 0; i < 8; i++) {
        SDL_Keycode old = pad_key(KEY_ACT[i]);
        int kept = old == SDLK_UNKNOWN;
        for (int j = 0; j < 8; j++) if (fin[j] == old) kept = 1;
        if (!kept) freed[nf++] = old;
    }
    for (int a = PA_SELECT + 1; a < PA_COUNT; a++)
        for (int j = 0; j < 8; j++) if (fin[j] != SDLK_UNKNOWN && pad_key(a) == fin[j]) { pad_set_key(a, nf ? freed[--nf] : SDLK_UNKNOWN); break; }
    for (int i = 0; i < 8; i++) pad_set_key(KEY_ACT[i], fin[i]);
    for (int s = 0; s < SC_COUNT; s++)
        for (int j = 0; j < 8; j++) if (fin[j] != SDLK_UNKNOWN && sc_key(s) == fin[j]) sc_drop_key(s);
    pad_cfg_save();
    mode = W_DONE;
    done_at = SDL_GetTicks();
}

static void next_step(void)
{
    step++;
    msg[0] = 0;
    if (step >= STEPS) { if (mode == W_PAD) finish_pad(); else finish_keys(); return; }
    take_rest();
}

static void back_step(void)
{
    msg[0] = 0;
    if (step <= (mode == W_KEYS ? KEY_FIRST : 0)) { mode = W_INTRO; return; }
    step--;
    got[step][0] = 0;
    kgot[step] = SDLK_UNKNOWN;
    take_rest();
}

static void skip_step(void)
{
    if (step != SELECT_STEP) return;
    got[step][0] = 0;
    kgot[step] = SDLK_UNKNOWN;
    next_step();
}

static void start(int m, SDL_JoystickID id)
{
    mode = m;
    dev = id;
    step = m == W_KEYS ? KEY_FIRST : 0;
    memset(got, 0, sizeof got);
    for (int i = 0; i < STEPS; i++) kgot[i] = SDLK_UNKNOWN;
    msg[0] = 0;
    started_at = SDL_GetTicks();
    take_rest();
}

static void take(const char *in)
{
    if (SDL_GetTicks() - started_at < 350) return;   /* the press that started it (a browser sends it after the pad appears) */
    for (int j = 0; j < step; j++) {
        if (strcmp(got[j], in)) continue;
        if (j == step - 1 && in[0] != 'b') return;   /* the stick or hat of the last step, still held */
        snprintf(msg, sizeof msg, "Already used for %s", NAME[j]);
        return;
    }
    snprintf(got[step], sizeof got[step], "%s", in);
    next_step();
}

static void take_key(SDL_Keycode k)
{
    const char *use = pad_key_use(k);
    if (pad_key_action(k) < 0 && use) { snprintf(msg, sizeof msg, "%s is kept for %s: pick another key", SDL_GetKeyName(k), use); return; }
    for (int j = KEY_FIRST; j < step; j++)
        if (kgot[j] == k) { snprintf(msg, sizeof msg, "Already used for %s", NAME[j]); return; }
    kgot[step] = k;
    next_step();
}

static void key(SDL_Keycode k)
{
    if (mode == W_DONE) { if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_ESCAPE || k == SDLK_SPACE) close_wiz(); return; }
    if (mode == W_INTRO) {
        if (k == SDLK_ESCAPE) close_wiz();
        else if (k != SDLK_UNKNOWN) start(W_KEYS, -1);
        return;
    }
    if (k == SDLK_ESCAPE) close_wiz();
    else if (k == SDLK_BACKSPACE) back_step();
    else if (k == SDLK_DELETE) skip_step();
    else if (mode == W_KEYS && k != SDLK_UNKNOWN) take_key(k);
}

int padwiz_event(const SDL_Event *e)
{
    if (mode == W_OFF) return 0;
    char in[12];
    switch (e->type) {
    case SDL_JOYDEVICEADDED:
        open_js(e->jdevice.which);
        if (mode == W_INTRO) start(W_PAD, SDL_JoystickGetDeviceInstanceID(e->jdevice.which));   /* a browser shows a pad on its first press */
        return 1;
    case SDL_JOYDEVICEREMOVED:
        for (int i = 0; i < MAX_JS; i++)
            if (opened[i] && SDL_JoystickInstanceID(opened[i]) == e->jdevice.which) { SDL_JoystickClose(opened[i]); opened[i] = NULL; }
        if (mode == W_PAD && e->jdevice.which == dev) { mode = W_INTRO; snprintf(msg, sizeof msg, "The controller was unplugged"); }
        return 1;
    case SDL_KEYDOWN:
        if (!e->key.repeat) key(e->key.keysym.sym);
        return 1;
    case SDL_JOYBUTTONDOWN:
        if (mode == W_INTRO) start(W_PAD, e->jbutton.which);
        else if (mode == W_DONE) { if (SDL_GetTicks() - done_at > 400) close_wiz(); }
        else if (mode == W_PAD && e->jbutton.which == dev) { snprintf(in, sizeof in, "b%d", e->jbutton.button); take(in); }
        return 1;
    case SDL_JOYHATMOTION: {
        int v = e->jhat.value;
        if (mode == W_PAD && e->jhat.which == dev && (v == SDL_HAT_UP || v == SDL_HAT_DOWN || v == SDL_HAT_LEFT || v == SDL_HAT_RIGHT)) { snprintf(in, sizeof in, "h%d.%d", e->jhat.hat, v); take(in); }
        return 1;
    }
    case SDL_JOYAXISMOTION: {
        int a = e->jaxis.axis, v = e->jaxis.value;
        /* a clear move away from where it rested at the step's start: no drift, and no trigger resting at -32768 */
        if (mode == W_PAD && e->jaxis.which == dev && a < 16 && abs(v) > 16000 && abs(v - rest[a]) > 16000) { snprintf(in, sizeof in, "%ca%d", v > 0 ? '+' : '-', a); take(in); }
        return 1;
    }
    case SDL_CONTROLLERBUTTONDOWN:
        if (mode == W_DONE && SDL_GetTicks() - done_at > 400) close_wiz();
        return 1;
    case SDL_KEYUP: case SDL_TEXTINPUT: case SDL_JOYBUTTONUP: case SDL_JOYBALLMOTION: case SDL_CONTROLLERBUTTONUP: case SDL_CONTROLLERAXISMOTION:
        return 1;
    default: return 0;
    }
}

static int in_box(int x, int y, int bx, int by, int bw, int bh) { return x >= bx && x < bx + bw && y >= by && y < by + bh; }

void padwiz_click(int x, int y)
{
    if (mode == W_OFF || SDL_GetTicks() - opened_at < 300) return;
    if (mode == W_INTRO) {
        if (in_box(x, y, 116, 192, 88, 20)) close_wiz();
    } else if (mode == W_DONE) { if (SDL_GetTicks() - done_at > 400) close_wiz(); }
    else if (in_box(x, y, 20, 200, 80, 18)) back_step();
    else if (in_box(x, y, 120, 200, 80, 18) && step == SELECT_STEP) skip_step();
    else if (in_box(x, y, 220, 200, 80, 18)) close_wiz();
}

/* ---- drawing ---- */
static float K, OX, OY;
static SDL_Color rgb(int c) { return (SDL_Color){(Uint8)(c >> 16), (Uint8)(c >> 8), (Uint8)c, 255}; }
static void rect(float x, float y, float w, float h, int c) { gfx_rect(OX + x * K, OY + y * K, w * K, h * K, rgb(c)); }
static void text(float x, float y, float px, int c, int align, const char *s) { gfx_text(OX + x * K, OY + y * K, px * K, rgb(c), align, s); }

static void disc(float cx, float cy, float r, int c)
{
    for (int i = -(int)r; i <= (int)r; i++) {
        float half = sqrtf(r * r - (float)i * i);
        rect(cx - half, cy + i, half * 2, 1, c);
    }
}

static void button(float x, float y, float w, float h, const char *label, int on)
{
    rect(x, y, w, h, on ? 0x4FC3F7 : 0x25324A);
    rect(x + 1, y + 1, w - 2, h - 2, 0x1D2A3F);
    text(x + w / 2, y + (h - 9) / 2, 9, on ? 0xE8ECF2 : 0x5A6678, 1, label);
}

/* Where each step's part sits on the drawing (fractions of its size) and how big a ring it gets (fraction of its width) */
static const struct { float x, y, r; } SPOT[STEPS] = {
    {.217f, .393f, .032f}, {.217f, .651f, .032f}, {.157f, .521f, .032f}, {.277f, .521f, .032f},
    {.790f, .695f, .045f}, {.881f, .521f, .045f}, {.698f, .521f, .045f}, {.790f, .351f, .045f},
    {.213f, .035f, .075f}, {.787f, .035f, .075f}, {.424f, .580f, .040f}, {.526f, .580f, .040f},
};

static void ring(float cx, float cy, float r, SDL_Color c)
{
    for (int i = -(int)r; i <= (int)r; i++) {
        float half = sqrtf(r * r - (float)i * i);
        gfx_rect(cx - half, cy + i, half * 2, 1, c);
    }
}

/* The controller drawing centred at (cx, cy), w wide, with the part of step hl lit (-1: none) */
static void draw_pad(float cx, float cy, float w, int hl)
{
    float h = w * gfx_padart_aspect(), x = OX + (cx - w / 2) * K, y = OY + (cy - h / 2) * K;
    gfx_padart(x, y, w * K);
    if (hl < 0) return;
    float t = (SDL_GetTicks() % 900) / 900.0f, pulse = 0.5f + 0.5f * sinf(t * 6.2832f);
    float px = x + SPOT[hl].x * w * K, py = y + SPOT[hl].y * h * K, r = SPOT[hl].r * w * K;
    ring(px, py, r * (1.25f + 0.25f * pulse), (SDL_Color){0xF2, 0xA3, 0x3A, (Uint8)(70 + 60 * pulse)});
    ring(px, py, r * 1.05f, (SDL_Color){0xF2, 0xA3, 0x3A, (Uint8)(120 + 80 * pulse)});
}

void padwiz_draw(float k, float ox, float oy)
{
    if (mode == W_OFF) return;
    K = k; OX = ox; OY = oy;
    gfx_backdrop_ui(k, ox, oy);
    if (mode == W_INTRO) {
        text(160, 12, 14, 0xF2A33A, 1, "Set up your controller");
        draw_pad(160, 82, 210, -1);
        text(160, 140, 9, 0xE8ECF2, 1, "Press any button on your controller,");
        text(160, 152, 9, 0xE8ECF2, 1, "or any key to use the keyboard.");
        text(160, 167, 8, 0x8793A6, 1, "Esc to skip");
        if (msg[0]) text(160, 178, 8, 0x3FD08B, 1, msg);
        button(116, 192, 88, 20, "Skip", 1);
        return;
    }
    if (mode == W_DONE) {
        text(160, 30, 18, 0x3FD08B, 1, "Done!");
        text(160, 56, 10, 0xE8ECF2, 1, dev >= 0 ? "Your controller is ready" : "Your keys are set");
        draw_pad(160, 112, 180, -1);
        text(160, 168, 8, 0x8793A6, 1, "Press A or Enter to continue");
        button(116, 188, 88, 22, "Continue", 1);
        return;
    }
    char line[64];
    int keys = mode == W_KEYS, first = keys ? KEY_FIRST : 0;
    text(12, 10, 12, 0xF2A33A, 0, keys ? "Set up the keyboard" : "Set up your controller");
    snprintf(line, sizeof line, "%d / %d", step - first + 1, STEPS - first);
    text(308, 12, 9, 0x8793A6, 2, line);
    draw_pad(160, 74, 190, step);
    snprintf(line, sizeof line, keys ? "Press a key for %s" : "Press %s", NAME[step]);
    text(160, 124, 13, 0xF2A33A, 1, line);
    if (keys) text(160, 144, 8, 0x8793A6, 1, "The arrow keys are the D-pad");
    else {
        SDL_Joystick *js = SDL_JoystickFromInstanceID(dev);
        text(160, 144, 8, 0x8793A6, 1, js && SDL_JoystickName(js) ? SDL_JoystickName(js) : "");
    }
    if (msg[0]) text(160, 160, 8, 0xE05A4F, 1, msg);
    text(160, 180, 7, 0x6F7D93, 1, step == SELECT_STEP ? "Backspace: back   Delete: skip   Esc: cancel" : "Backspace: back   Esc: cancel");
    button(20, 200, 80, 18, "Back", 1);
    button(120, 200, 80, 18, "Skip", step == SELECT_STEP);
    button(220, 200, 80, 18, "Cancel", 1);
}
