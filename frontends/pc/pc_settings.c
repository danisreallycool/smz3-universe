#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "pc_compat.h"
#include "pc_hints.h"
#include "pc_gfx.h"
#include "pc_help.h"
#include "pc_discord.h"
#include "pc_pad.h"
#include "pc_padwiz.h"
#include "pc_settings.h"
#include "../../core/coop/smz3_coop_draw.h"
#include "pc_shortcuts.h"
#include "pc_store.h"
#include "smz3_shortcuts.h"
#include "smz3_state.h"
#ifdef __EMSCRIPTEN__
#include "web.h"
#endif

enum { S_OFF, S_MAIN, S_PAD, S_REBIND, S_FILES, S_SC, S_SCBIND };
enum { M_PAD = -1, M_SC = -2, M_QUIT = -3, M_WIZ = -4 };   /* the main page's rows after the settings */
static const char *quit_label = "Quit";   /* "Back to main menu" while a run is played */
static int in_run;   /* the controller setup is the menu's: the game loop does not run it */

void settings_quit_label(const char *label) { quit_label = label; in_run = strcmp(label, "Quit") != 0; }
#ifdef __linux__
#define VIDEO_ROWS 12
#else
#define VIDEO_ROWS 11   /* no Screens row: two windows only exist on Linux */
#endif
static int vskip;   /* two windows: no Full screen and Window size rows (both fill their displays) */
#define VROWS (VIDEO_ROWS - vskip)
static const char *const ASPECTS[] = {"Run default", "4:3", "8:7 (square pixels)", "Stretch", "Pixel perfect"};
static const char *const FILTERS[] = {"Sharp", "Smooth", "Scanlines", "LCD grid"};
static const char *const SIZES[] = {"720p", "1080p", "1440p", "Desktop"};
static const char *const MM_SIDES[] = {"Right", "Left", "Off"};
static const char *const MM_SIZES[] = {"Small", "Medium", "Large"};
static const char *const CORNERS[] = {"% and time", "% only", "Off"};
static const char *const SCREENS[] = {"Auto", "Single", "Dual"};
static int ff_speed = 4;
static int menu_music = 1, seed_code, mr_where, alerts = 1, wg_notices = 1, pad_wizard;
static int co_tunic, co_label = 1, co_names = 1, co_sounds = 1, discord, discord_code;
static int vid_size = 1, vid_aspect, vid_filter, mm_side, mm_size = 2, ch_hide, corner, screens;   /* screens: 0 auto, 1 single, 2 dual */   /* ch_hide: bits of the daily challenge info not shown in game */
#define ROW_H 22
#define SHOWN 8
#define PAD_ROWS (PA_COUNT + 4)   /* the buttons, then Controller setup, Item shortcuts, Reset to defaults and Back */

static SettingsHooks hk;
static int screen, cursor, scroll, rebind_action;
static int direct, sc_from_pad;   /* opened straight at a page from the menu's Options (Back closes it); shortcuts reached from Buttons and keys */
static Uint32 rebind_until;
static char sc_msg[96];   /* the last bind's result on the item shortcuts screen */

typedef struct { char name[200]; int dir; } Entry;
static Entry *entries;
static int entry_count;
static char cwd[1024];

void settings_init(const SettingsHooks *hooks) { hk = *hooks; }
int settings_active(void) { return screen != S_OFF; }
void settings_open(void) { screen = S_MAIN; cursor = 0; scroll = 0; direct = 0; }
void settings_open_shortcuts(void) { screen = S_SC; cursor = 0; scroll = 0; sc_msg[0] = 0; sc_from_pad = 0; direct = 1; }
void settings_open_page(int video) { screen = video ? S_MAIN : S_PAD; cursor = 0; scroll = 0; sc_msg[0] = 0; direct = 1; }

/* The main page: the settings shown here (settings_cfg_shown), then Buttons and keys, Item shortcuts and Quit. */
static int main_rows(int *ids)
{
    int n = 0;
    for (int r = 0; r < CFG_COUNT; r++) if (settings_cfg_shown(r)) ids[n++] = r;
    ids[n++] = M_PAD;
    if (!in_run) ids[n++] = M_WIZ;
    ids[n++] = M_SC;
    if (!direct) ids[n++] = M_QUIT;
    return n;
}

static int main_row(int i)
{
    int ids[CFG_COUNT + 4], n = main_rows(ids);
    return i >= 0 && i < n ? ids[i] : M_QUIT;
}

static int main_index(int id)
{
    int ids[CFG_COUNT + 4], n = main_rows(ids);
    for (int i = 0; i < n; i++) if (ids[i] == id) return i;
    return 0;
}

int settings_aspect(void) { return vid_aspect; }
int settings_filter(void) { return vid_filter; }
const char *settings_aspect_name(void) { return ASPECTS[vid_aspect]; }

static void video_save(void)
{
    char t[512];
    int n = snprintf(t, sizeof t, "fs=%d\nsize=%d\naspect=%d\nfilter=%d\nminimap=%d\nminimap_size=%d\nchallenge_hide=%d\ncorner=%d\nscreens=%d\nff=%d\nmenu_music=%d\nseed_code=%d\nmaprando_where=%d\nrace_alerts=%d\nwg_notices=%d\npad_wizard=%d\nco_tunic=%d\nco_label=%d\nco_names=%d\nco_sounds=%d\ndiscord=%d\ndiscord_code=%d\n", hk.is_fullscreen ? hk.is_fullscreen() : 0, vid_size, vid_aspect, vid_filter, mm_side, mm_size, ch_hide, corner, screens, ff_speed, menu_music, seed_code, mr_where, alerts, wg_notices, pad_wizard, co_tunic, co_label, co_names, co_sounds, discord, discord_code);
    store_write(store_path("video.cfg"), t, (size_t)n);
}

void settings_video_save_state(void) { video_save(); }
int settings_menu_music(void) { return menu_music; }
void settings_set_menu_music(int on) { menu_music = on; video_save(); }
int settings_seed_code(void) { return seed_code; }
void settings_set_seed_code(int on) { seed_code = on; video_save(); }
void settings_set_co_tunic(int tunic) { co_tunic = tunic >= 0 && tunic < SMZ_TUNICS ? tunic : 0; video_save(); }
int settings_mr_where(void) { return mr_where; }
void settings_set_mr_where(int where) { mr_where = where; video_save(); }

static void apply_size(void)
{
    static const int W[] = {1280, 1920, 2560}, H[] = {720, 1080, 1440};
    if (hk.window_size) { if (vid_size < 3) hk.window_size(W[vid_size], H[vid_size]); else hk.window_size(0, 0); }
}
void settings_apply_size(void) { apply_size(); }
void settings_set_two_windows(int on) { vskip = on ? 2 : 0; }

void settings_cycle_aspect(void) { vid_aspect = (vid_aspect + 1) % 5; video_save(); char m[64]; snprintf(m, sizeof m, "Aspect: %s", ASPECTS[vid_aspect]); hk.note(m); }
void settings_cycle_filter(void) { vid_filter = (vid_filter + 1) % 4; video_save(); char m[64]; snprintf(m, sizeof m, "Filter: %s", FILTERS[vid_filter]); hk.note(m); }

void settings_video_load(void)
{
    size_t n;
    char *t = (char *)store_read(store_path("video.cfg"), &n);
    int fs = 0;
    if (t) {
        t[n] = 0;
        for (char *line = strtok(t, "\n"); line; line = strtok(NULL, "\n")) {
            int v = atoi(strchr(line, '=') ? strchr(line, '=') + 1 : "0");
            if (!strncmp(line, "fs=", 3)) fs = v;
            else if (!strncmp(line, "size=", 5) && v >= 0 && v < 4) vid_size = v;
            else if (!strncmp(line, "aspect=", 7) && v >= 0 && v < 5) vid_aspect = v;
            else if (!strncmp(line, "minimap_size=", 13) && atoi(line + 13) >= 0 && atoi(line + 13) < 3) mm_size = atoi(line + 13);
            else if (!strncmp(line, "minimap=", 8) && atoi(line + 8) >= 0 && atoi(line + 8) < 3) mm_side = atoi(line + 8);
            else if (!strncmp(line, "filter=", 7) && v >= 0 && v < 4) vid_filter = v;
            else if (!strncmp(line, "challenge_hide=", 15)) ch_hide = v & 15;
            else if (!strncmp(line, "corner=", 7) && v >= 0 && v < 3) corner = v;
            else if (!strncmp(line, "screens=", 8) && v >= 0 && v < 3) screens = v;
            else if (!strncmp(line, "menu_music=", 11)) menu_music = v != 0;
            else if (!strncmp(line, "seed_code=", 10)) seed_code = v != 0;
            else if (!strncmp(line, "maprando_where=", 15)) mr_where = v >= 0 && v <= 2 ? v : 0;
            else if (!strncmp(line, "race_alerts=", 12)) alerts = v != 0;
            else if (!strncmp(line, "wg_notices=", 11)) wg_notices = v != 0;
            else if (!strncmp(line, "co_tunic=", 9)) co_tunic = v >= 0 && v < SMZ_TUNICS ? v : 0;
            else if (!strncmp(line, "co_label=", 9)) co_label = v != 0;
            else if (!strncmp(line, "co_names=", 9)) co_names = v != 0;
            else if (!strncmp(line, "co_sounds=", 10)) co_sounds = v != 0;
            else if (!strncmp(line, "discord=", 8)) discord = v != 0;
            else if (!strncmp(line, "discord_code=", 13)) discord_code = v != 0;
            else if (!strncmp(line, "pad_wizard=", 11)) pad_wizard = v != 0;
            else if (!strncmp(line, "ff=", 3) && (v == 2 || v == 3 || v == 4 || v == 6 || v == 8)) ff_speed = v;
        }
        free(t);
    }
    if (!fs) apply_size();
    if (fs && hk.is_fullscreen && !hk.is_fullscreen()) hk.fullscreen();
}

static void video_change(int row, int dir)
{
    if (row == 0) { hk.fullscreen(); }
    else if (row == 1) { vid_size = (vid_size + dir + 4) % 4; if (!hk.is_fullscreen()) apply_size(); }
    else if (row == 2) vid_aspect = (vid_aspect + dir + 5) % 5;
    else if (row == 3) vid_filter = (vid_filter + dir + 4) % 4;
    else if (row == 4) mm_side = (mm_side + dir + 3) % 3;
    else if (row == 5) mm_size = (mm_size + dir + 3) % 3;
    else if (row >= 6 && row < 10) ch_hide ^= 1 << (row - 6);
    else if (row == 10) corner = (corner + dir + 3) % 3;
    else if (row == 11) { screens = (screens + dir + 3) % 3; hk.note("Screens: this changes the next time SMZ3 opens"); }
    video_save();
}

/* the compact video panel shown over the game */
const char *settings_video_row(int row, char *val, size_t cap)
{
    static const char *const L[] = {"Full screen", "Window size", "Aspect ratio", "Filter", "Minimap", "Minimap size",
                                              "Challenge: window clock", "Challenge: own time", "Challenge: goal and hints", "Challenge: next hint in", "Corner info", "Screens"};
    const char *v[] = {hk.is_fullscreen() ? "On" : "Off", SIZES[vid_size], ASPECTS[vid_aspect], FILTERS[vid_filter], MM_SIDES[mm_side], MM_SIZES[mm_size],
                                 ch_hide & 1 ? "Hidden" : "Shown", ch_hide & 2 ? "Hidden" : "Shown", ch_hide & 4 ? "Hidden" : "Shown", ch_hide & 8 ? "Hidden" : "Shown", CORNERS[corner], SCREENS[screens]};
    if (row < 0 || row >= VROWS) row = 0;
    row += vskip;
    snprintf(val, cap, "%s", v[row]);
    return L[row];
}
int settings_video_rows(void) { return VROWS; }
void settings_video_change(int row, int dir) { if (row >= 0 && row < VROWS) video_change(row + vskip, dir); }
int settings_minimap_side(void) { return mm_side; }
int settings_corner(void) { return corner; }
int settings_screens(void) { return screens; }
int settings_ff_speed(void) { return ff_speed; }
void settings_ff_next(void) { ff_speed = ff_speed == 2 ? 3 : ff_speed == 3 ? 4 : ff_speed == 4 ? 6 : ff_speed == 6 ? 8 : 2; video_save(); }

int settings_screens_saved(void)
{
    size_t n;
    char *t = (char *)store_read(store_path("video.cfg"), &n);
    if (!t) return 0;
    t[n] = 0;
    const char *at = strstr(t, "screens=");
    int v = at ? atoi(at + 8) : 0;
    free(t);
    return v >= 0 && v < 3 ? v : 0;
}
float settings_minimap_scale(void) { return mm_size == 0 ? 0.6f : mm_size == 1 ? 0.8f : 1.0f; }
int settings_challenge_show(int what) { return !(ch_hide >> what & 1); }
int settings_race_alerts(void) { return alerts; }
int settings_wg_notices(void) { return wg_notices; }
int settings_co_tunic(void) { return co_tunic; }
int settings_co_label(void) { return co_label; }
int settings_co_names(void) { return co_names; }
int settings_co_sounds(void) { return co_sounds; }
int settings_discord(void) { return discord; }
int settings_discord_code(void) { return discord_code; }
int settings_pad_wizard(void) { return pad_wizard; }
void settings_set_pad_wizard(int done) { pad_wizard = done; video_save(); }

/* ---- the one list of settings, for both screens ---- */

static int *cfg_qslot, cfg_qslots;   /* the run's active save slot, while a run is played */
void settings_run(int *qslot, int qslots) { cfg_qslot = qslot; cfg_qslots = qslots; }

int settings_cfg_shown(int row)
{
    int dual = vskip != 0;
    switch (row) {
    case CFG_SLOT: return cfg_qslot != NULL && cfg_qslots > 0;
    case CFG_FULLSCREEN: case CFG_SIZE: case CFG_MINIMAP: case CFG_MINIMAP_SIZE: case CFG_CORNER: return !dual;
    case CFG_ROW: case CFG_WEAPONS: return dual && !smz3_sm_alone();   /* the touch rows over the RUN tab's map */
    case CFG_FIXED: return dual && cfg_qslot != NULL && !smz3_sm_alone();   /* A Link to the Past's dungeons */
    case CFG_DISCORD: return discord_available();
    case CFG_DISCORD_CODE: return discord_available() && discord;
#ifndef __linux__
    case CFG_SCREENS: return 0;   /* two windows only exist on Linux */
#endif
    default: return row >= 0 && row < CFG_COUNT;
    }
}

const char *settings_cfg_section(int row)
{
    return row <= CFG_SPEED ? "GAME" : row <= CFG_SCREENS ? "SCREEN" : row <= CFG_FIXED ? "TRACKER" : row == CFG_ALERTS ? "RACES AND CHAT" : row == CFG_WGOALS ? "WORLD GOALS" : row <= CFG_DISCORD_CODE ? "CO-OP" : "DAILY CHALLENGE";
}

const char *settings_cfg_row(int row, char *val, size_t cap)
{
    static const char *const L[CFG_COUNT] = {"Active save slot", "Fast-forward speed", "Full screen", "Window size", "Aspect ratio",
                                             "Filter", "Minimap", "Minimap size", "Corner info", "Screens", "Shortcut row", "Weapon row",
                                             "Fixed keys", "Race alerts and chat", "World goal notices", "Tunic colour", "Show my name to partners",
                                             "Partner names", "Partner sounds", "Discord activity", "Room code on Discord", "Challenge: window clock", "Challenge: own time", "Challenge: goal and hints",
                                             "Challenge: next hint in"};
    if (row < 0 || row >= CFG_COUNT) row = CFG_SPEED;
    switch (row) {
    case CFG_SLOT: snprintf(val, cap, "Slot %d", cfg_qslot ? *cfg_qslot + 1 : 1); break;
    case CFG_SPEED: snprintf(val, cap, "x%d", ff_speed); break;
    case CFG_FULLSCREEN: snprintf(val, cap, "%s", hk.is_fullscreen && hk.is_fullscreen() ? "On" : "Off"); break;
    case CFG_SIZE: snprintf(val, cap, "%s", SIZES[vid_size]); break;
    case CFG_ASPECT: snprintf(val, cap, "%s", ASPECTS[vid_aspect]); break;
    case CFG_FILTER: snprintf(val, cap, "%s", FILTERS[vid_filter]); break;
    case CFG_MINIMAP: snprintf(val, cap, "%s", MM_SIDES[mm_side]); break;
    case CFG_MINIMAP_SIZE: snprintf(val, cap, "%s", MM_SIZES[mm_size]); break;
    case CFG_CORNER: snprintf(val, cap, "%s", CORNERS[corner]); break;
    case CFG_SCREENS: snprintf(val, cap, "%s", SCREENS[screens]); break;
    case CFG_ROW: snprintf(val, cap, "%s", sc_row_shown() ? "Shown" : "Hidden"); break;
    case CFG_WEAPONS: snprintf(val, cap, "%s", sc_weapon_row_shown() ? "Shown" : "Hidden"); break;
    case CFG_FIXED: snprintf(val, cap, "%s", hints_fixed_keys() ? "Shown" : "Hidden"); break;
    case CFG_ALERTS: snprintf(val, cap, "%s", alerts ? "Shown" : "Hidden"); break;
    case CFG_WGOALS: snprintf(val, cap, "%s", wg_notices ? "On" : "Off"); break;
    case CFG_CO_TUNIC: snprintf(val, cap, "%s", SMZ_TUNIC_NAMES[co_tunic]); break;
    case CFG_CO_LABEL: snprintf(val, cap, "%s", co_label ? "On" : "Off"); break;
    case CFG_CO_NAMES: snprintf(val, cap, "%s", co_names ? "Shown" : "Hidden"); break;
    case CFG_CO_SOUNDS: snprintf(val, cap, "%s", co_sounds ? "On" : "Off"); break;
    case CFG_DISCORD: snprintf(val, cap, "%s", discord ? "On" : "Off"); break;
    case CFG_DISCORD_CODE: snprintf(val, cap, "%s", discord_code ? "Shown" : "Hidden"); break;
    default: snprintf(val, cap, "%s", ch_hide >> (row - CFG_DAILY) & 1 ? "Hidden" : "Shown"); break;
    }
    return L[row];
}

const char *settings_cfg_note(int row)
{
    if (row == CFG_SCREENS) return "Dual puts the tracker on a second screen, single puts it over the game. It changes the next time SMZ3 opens.";
    if (row == CFG_DISCORD) return "Shows your co-op run on your Discord profile while Discord is open on this computer.";
    if (row == CFG_CO_TUNIC) return "Your tunic in a co-op run of A Link to the Past, as you and your partners see it.";
    if (row == CFG_CO_LABEL) return "Your name over your head on your partners' screens.";
    if (row == CFG_CO_NAMES) return "Your partners' names over their heads on this screen.";
    if (row == CFG_CO_SOUNDS) return "The sounds your partners make when they are near you.";
    if (row == CFG_WEAPONS) return "Tap a slot to equip its item on Y, a beam to turn it on or off, or a weapon to pick it (again: back to the beam). Hold a slot to change it.";
    return NULL;
}

void settings_cfg_change(int row, int dir)
{
    switch (row) {
    case CFG_SLOT: if (cfg_qslot && cfg_qslots) *cfg_qslot = (*cfg_qslot + cfg_qslots + dir) % cfg_qslots; return;
    case CFG_SPEED: {
        static const int SP[] = {2, 3, 4, 6, 8};
        int i = 0;
        while (i < 4 && SP[i] != ff_speed) i++;
        ff_speed = SP[(i + 5 + dir) % 5];
        break;
    }
    case CFG_ROW: sc_toggle_row(); return;
    case CFG_WEAPONS: sc_toggle_weapon_row(); return;
    case CFG_FIXED: hints_set_fixed_keys(!hints_fixed_keys()); return;
    case CFG_ALERTS: alerts = !alerts; video_save(); return;
    case CFG_WGOALS: wg_notices = !wg_notices; video_save(); return;
    case CFG_CO_TUNIC: co_tunic = (co_tunic + SMZ_TUNICS + dir) % SMZ_TUNICS; video_save(); return;
    case CFG_CO_LABEL: co_label = !co_label; video_save(); return;
    case CFG_CO_NAMES: co_names = !co_names; video_save(); return;
    case CFG_CO_SOUNDS: co_sounds = !co_sounds; video_save(); return;
    case CFG_DISCORD: discord = !discord; video_save(); return;
    case CFG_DISCORD_CODE: discord_code = !discord_code; video_save(); return;
    case CFG_FULLSCREEN: video_change(0, dir); return;
    case CFG_SIZE: video_change(1, dir); return;
    case CFG_ASPECT: video_change(2, dir); return;
    case CFG_FILTER: video_change(3, dir); return;
    case CFG_MINIMAP: video_change(4, dir); return;
    case CFG_MINIMAP_SIZE: video_change(5, dir); return;
    case CFG_CORNER: video_change(10, dir); return;
    case CFG_SCREENS: video_change(11, dir); return;
    default: if (row >= CFG_DAILY && row < CFG_COUNT) video_change(6 + row - CFG_DAILY, dir); return;
    }
    video_save();
}

void settings_cfg_reset(void)
{
    if (cfg_qslot) *cfg_qslot = 0;
    ff_speed = 4;
    vid_aspect = 0;
    video_save();
}

/* ---- file browser ---- */
static int is_rom_name(const char *n)
{
    const char *dot = strrchr(n, '.');
    if (!dot) return 0;
    return !strcasecmp(dot, ".sfc") || !strcasecmp(dot, ".smc") || !strcasecmp(dot, ".zip") || !strcasecmp(dot, ".bin") || !strcasecmp(dot, ".rom");
}

static int entry_cmp(const void *a, const void *b)
{
    const Entry *x = a, *y = b;
    if (x->dir != y->dir) return y->dir - x->dir;
    return strcasecmp(x->name, y->name);
}

static void list_dir(const char *path)
{
    free(entries);
    entries = NULL;
    entry_count = 0;
    int cap = 64;
    entries = malloc(sizeof(Entry) * (size_t)cap);
    snprintf(cwd, sizeof cwd, "%s", path);
    size_t l = strlen(cwd);
    while (l > 1 && (cwd[l - 1] == '/' || cwd[l - 1] == '\\') && !(l == 3 && cwd[1] == ':')) cwd[--l] = 0;
    DIR *d = opendir(cwd);
    if (d) {
        struct dirent *e;
        while ((e = readdir(d))) {
            if (e->d_name[0] == '.' || strlen(e->d_name) >= sizeof entries[0].name) continue;
            char full[1400];
            struct stat st;
            snprintf(full, sizeof full, "%s/%s", cwd, e->d_name);
            if (stat(full, &st)) continue;
            int dir = S_ISDIR(st.st_mode);
            if (!dir && !is_rom_name(e->d_name)) continue;
            if (entry_count == cap) { cap *= 2; entries = realloc(entries, sizeof(Entry) * (size_t)cap); }
            snprintf(entries[entry_count].name, sizeof entries[0].name, "%s", e->d_name);
            entries[entry_count++].dir = dir;
        }
        closedir(d);
    }
    qsort(entries, (size_t)entry_count, sizeof(Entry), entry_cmp);
    cursor = 0;
    scroll = 0;
}

/* rows: 0 "use this folder", 1 "up one level", then the entries */
static int file_rows(void) { return entry_count + 2; }

static void go_up(void)
{
    char up[1024];
    snprintf(up, sizeof up, "%s", cwd);
    char *s = strrchr(up, '/');
    char *b = strrchr(up, '\\');
    if (b && (!s || b > s)) s = b;
    if (!s) return;
    if (s == up) up[1] = 0; else if (s[-1] == ':') s[1] = 0; else *s = 0;
    list_dir(up);
}

void settings_open_files(void)
{
#ifdef __EMSCRIPTEN__
    web_pick_files();   /* the browser's own picker: the files land in /incoming, which the menu takes */
    return;
#endif
    const char *home = getenv("HOME");
    if (!home) home = getenv("USERPROFILE");
    char start[1024] = ".";
    size_t ln;
    char *last = (char *)store_read(store_path("browse.txt"), &ln);
    struct stat lst;
    if (last) { last[ln] = 0; last[strcspn(last, "\r\n")] = 0; }
    /* a removed folder or an unmounted card: its nearest parent that is still there */
    for (char *s; last && last[0] && (stat(last, &lst) || !S_ISDIR(lst.st_mode)) && (s = strrchr(last, '/')) && s > last && s[-1] != ':';) *s = 0;
    if (last && last[0] && !stat(last, &lst) && S_ISDIR(lst.st_mode) && strcmp(last, "/")) snprintf(start, sizeof start, "%s", last);
    else if (home) {
        snprintf(start, sizeof start, "%s/Downloads", home);
        struct stat st;
        if (stat(start, &st) || !S_ISDIR(st.st_mode)) snprintf(start, sizeof start, "%s", home);
    }
    free(last);
    list_dir(start);
    screen = S_FILES;
}

static void remember_folder(void) { store_write(store_path("browse.txt"), cwd, strlen(cwd)); }

static void leave_files(void)
{
    screen = S_OFF;
}

static void file_pick(int row)
{
    if (row == 0) {
        remember_folder();
        hk.note(hk.setup(cwd));
        leave_files();
    } else if (row == 1) go_up();
    else {
        Entry e = entries[row - 2];
        char full[1400];
        snprintf(full, sizeof full, "%s/%s", cwd, e.name);
        if (e.dir) list_dir(full);
        else { remember_folder(); hk.note(hk.setup(full)); leave_files(); }
    }
}

/* ---- input ---- */
static void clamp_scroll(int rows)
{
    if (cursor < scroll) scroll = cursor;
    if (cursor >= scroll + SHOWN) scroll = cursor - SHOWN + 1;
    if (scroll > rows - SHOWN) scroll = rows - SHOWN;
    if (scroll < 0) scroll = 0;
}

static int rows_of(void)
{
    int ids[CFG_COUNT + 4];
    return screen == S_MAIN ? main_rows(ids) : screen == S_PAD ? PAD_ROWS : screen == S_SC ? SC_COUNT + 1 : screen == S_FILES ? file_rows() : 0;
}

/* Back: to the page it came from, or closed when it was opened straight at this page */
static void go_back(void)
{
    int from = screen;
    scroll = 0;
    if (screen == S_MAIN) screen = S_OFF;
    else if (screen == S_FILES) leave_files();
    else if (screen == S_SC && sc_from_pad) { screen = S_PAD; cursor = PA_COUNT + 1; }
    else if (direct && (from == S_PAD || from == S_SC)) screen = S_OFF;
    else { screen = S_MAIN; cursor = main_index(from == S_SC ? M_SC : M_PAD); }
}

void settings_nav(UiButton b)
{
    int rows = rows_of();
    if (screen == S_REBIND || screen == S_SCBIND) return;
    if (b == BTN_DOWN && cursor < rows - 1) cursor++;
    else if (b == BTN_UP && cursor > 0) cursor--;
    else if ((b == BTN_LEFT || b == BTN_RIGHT) && screen == S_MAIN && main_row(cursor) >= 0) settings_cfg_change(main_row(cursor), b == BTN_RIGHT ? 1 : -1);
    else if ((b == BTN_R || b == BTN_L) && screen == S_SC) cursor = b == BTN_R ? (cursor + SHOWN < rows ? cursor + SHOWN : rows - 1) : (cursor > SHOWN ? cursor - SHOWN : 0);
    else if (b == BTN_R && screen == S_FILES) cursor = cursor + SHOWN < rows ? cursor + SHOWN : rows - 1;
    else if (b == BTN_L && screen == S_FILES) cursor = cursor > SHOWN ? cursor - SHOWN : 0;
    else if (b == BTN_B) go_back();
    else if (b == BTN_A) {
        if (screen == S_MAIN) {
            int id = main_row(cursor);
            if (id >= 0) settings_cfg_change(id, 1);
            else if (id == M_PAD) { screen = S_PAD; cursor = 0; scroll = 0; sc_msg[0] = 0; }
            else if (id == M_WIZ) { screen = S_OFF; padwiz_open(); }
            else if (id == M_SC) { screen = S_SC; cursor = 0; scroll = 0; sc_msg[0] = 0; sc_from_pad = 0; }
            else hk.quit();
        } else if (screen == S_PAD) {
            if (cursor < PA_COUNT) { rebind_action = cursor; rebind_until = SDL_GetTicks() + 6000; screen = S_REBIND; }
            else if (cursor == PA_COUNT && in_run) snprintf(sc_msg, sizeof sc_msg, "Controller setup: open it from the main menu");
            else if (cursor == PA_COUNT) { screen = S_OFF; padwiz_open(); }
            else if (cursor == PA_COUNT + 1) { screen = S_SC; cursor = 0; scroll = 0; sc_msg[0] = 0; sc_from_pad = 1; }
            else if (cursor == PA_COUNT + 2) { pad_cfg_reset(); pad_cfg_save(); snprintf(sc_msg, sizeof sc_msg, "Back to the default keys and buttons"); }
            else go_back();
        } else if (screen == S_SC) {
            if (cursor < SC_COUNT) { rebind_action = cursor; rebind_until = SDL_GetTicks() + 6000; screen = S_SCBIND; }
            else go_back();
        } else if (screen == S_FILES) file_pick(cursor);
    }
    clamp_scroll(rows_of());
}

void settings_click(int x, int y)
{
    if (screen == S_OFF || screen == S_REBIND || screen == S_SCBIND || x < 8 || x >= 312 || y < 32) return;
    int i = (y - 32) / ROW_H, r = scroll + i;
    if (i >= SHOWN || r >= rows_of()) return;
    if (r == cursor) settings_nav(BTN_A);   /* the second click on a row, or a double click, opens it */
    else { cursor = r; clamp_scroll(rows_of()); }
}

void settings_wheel(int dy)
{
    for (int i = 0; i < 3 && dy; i++) settings_nav(dy > 0 ? BTN_UP : BTN_DOWN);
}

int settings_raw(const SDL_Event *e, int code)
{
    if (screen == S_SCBIND) {
        const char *err = NULL;
        const char *name = smz_shortcuts[rebind_action].name;
        if (e->type == SDL_KEYDOWN && e->key.repeat) return 1;
        if (e->type == SDL_KEYDOWN && e->key.keysym.sym == SDLK_ESCAPE) { screen = S_SC; return 1; }
        if (e->type == SDL_KEYDOWN && e->key.keysym.sym == SDLK_DELETE) { sc_clear(rebind_action); snprintf(sc_msg, sizeof sc_msg, "%s has no key or button now", name); screen = S_SC; return 1; }
        int owner = -1, old = sc_pad(rebind_action);
        if (e->type == SDL_KEYDOWN) err = sc_bind_key(rebind_action, e->key.keysym.sym);
        else if (code >= 0) {   /* a button of an action moves here and the action takes the shortcut's old one: a pad has no free buttons */
            int fixed = (code >= SDL_CONTROLLER_BUTTON_DPAD_UP && code <= SDL_CONTROLLER_BUTTON_DPAD_RIGHT) || code == SDL_CONTROLLER_BUTTON_GUIDE;
            for (int i = 0; i < SC_COUNT && !fixed; i++) if (i != rebind_action && sc_pad(i) == code) fixed = 1;
            for (int a = PA_B; a <= PA_SELECT && !fixed && old < 0; a++)   /* an SNES button is never left without one */
                if (pad_code(a) == code) { snprintf(sc_msg, sizeof sc_msg, "%s is the SNES %s button", pad_code_name(code), pad_action_name(a)); screen = S_SC; return 1; }
            for (int a = 0; a < PA_COUNT && !fixed; a++) if (pad_code(a) == code) { pad_set(a, old); owner = a; }
            if (owner >= 0) pad_cfg_save();
            err = sc_bind_pad(rebind_action, code);
        }
        else return 0;
        if (err) snprintf(sc_msg, sizeof sc_msg, "%s", err);
        else if (owner >= 0 && old >= 0) snprintf(sc_msg, sizeof sc_msg, "%s is on %s, %s took its old button", name, pad_code_name(code), pad_action_name(owner));
        else if (owner >= 0) snprintf(sc_msg, sizeof sc_msg, "%s is on %s (%s lost it)", name, pad_code_name(code), pad_action_name(owner));
        else snprintf(sc_msg, sizeof sc_msg, "%s is on %s", name, e->type == SDL_KEYDOWN ? SDL_GetKeyName(e->key.keysym.sym) : pad_code_name(code));
        screen = S_SC;
        return 1;
    }
    if (screen != S_REBIND) return 0;
    if (e->type == SDL_KEYDOWN && e->key.repeat) return 1;
    if (e->type == SDL_KEYDOWN && e->key.keysym.sym == SDLK_ESCAPE) { screen = S_PAD; return 1; }
    const char *name = pad_action_name(rebind_action);
    if (e->type == SDL_KEYDOWN && pad_keyed(rebind_action)) {
        SDL_Keycode key = e->key.keysym.sym;
        const char *use = pad_key_use(key);
        if (key == SDLK_DELETE) { pad_set_key(rebind_action, SDLK_UNKNOWN); pad_set(rebind_action, -1); pad_cfg_save(); snprintf(sc_msg, sizeof sc_msg, "%s has no key or button now", name); }
        else if (key == pad_key(rebind_action)) sc_msg[0] = 0;
        else if (pad_key_action(key) >= 0) {   /* another button's key: the two swap, so taking S for jump just works */
            int other = pad_key_action(key);
            pad_set_key(other, pad_key(rebind_action));
            pad_set_key(rebind_action, key);
            snprintf(sc_msg, sizeof sc_msg, "%s is on %s, %s took its old key", name, SDL_GetKeyName(key), pad_action_name(other));
        }
        else if (use) {   /* the dialog stays open for another key */
            snprintf(sc_msg, sizeof sc_msg, "%s is kept for %s: pick another key", SDL_GetKeyName(key), use);
            rebind_until = SDL_GetTicks() + 6000;
            return 1;
        }
        else {   /* an item shortcut's key goes to the button; the shortcut keeps its controller button */
            int taken = -1;
            for (int i = 0; i < SC_COUNT && taken < 0; i++) if (sc_key(i) == key) taken = i;
            if (taken >= 0) sc_drop_key(taken);
            pad_set_key(rebind_action, key);
            if (taken >= 0) snprintf(sc_msg, sizeof sc_msg, "%s is on %s (the %s shortcut lost it)", name, SDL_GetKeyName(key), smz_shortcuts[taken].name);
            else snprintf(sc_msg, sizeof sc_msg, "%s is on %s", name, SDL_GetKeyName(key));
        }
        screen = S_PAD;
        return 1;
    }
    if (code >= 0) {   /* like the keys: another action's button swaps, a shortcut's is taken from it */
        int old = pad_code(rebind_action), other = -1, taken = -1;
        if (code == old) { sc_msg[0] = 0; screen = S_PAD; return 1; }
        for (int a = 0; a < PA_COUNT; a++) if (a != rebind_action && pad_code(a) == code) { pad_set(a, old); other = a; }
        for (int i = 0; i < SC_COUNT; i++) if (sc_pad(i) == code) { sc_drop_pad(i); taken = i; }
        pad_set(rebind_action, code);
        pad_cfg_save();
        if (other >= 0) snprintf(sc_msg, sizeof sc_msg, "%s is on %s, %s %s", name, pad_code_name(code), pad_action_name(other), old >= 0 ? "took its old button" : "has no button now");
        else if (taken >= 0) snprintf(sc_msg, sizeof sc_msg, "%s is on %s (the %s shortcut lost it)", name, pad_code_name(code), smz_shortcuts[taken].name);
        else snprintf(sc_msg, sizeof sc_msg, "%s is on %s", name, pad_code_name(code));
        screen = S_PAD;
        return 1;
    }
    return e->type == SDL_KEYDOWN;
}

/* ---- drawing ---- */
static SDL_Color col(int i) { return gfx_ui_color(i); }

static void rect(float k, float ox, float oy, float x, float y, float w, float h, int c) { gfx_rect_idx(k, ox, oy, x, y, w, h, c); }
static void text(float k, float ox, float oy, float x, float y, int c, int align, const char *s) { gfx_text(ox + x * k, oy + y * k, 12 * k, col(c), align, s); }

static void row(float k, float ox, float oy, int i, const char *left, const char *right, int selected)
{
    float y = 32 + i * ROW_H;
    rect(k, ox, oy, 8, y, 304, ROW_H - 3, selected ? 2 : 1);
    if (selected) rect(k, ox, oy, 8, y, 4, ROW_H - 3, 5);
    text(k, ox, oy, 20, y + 1, 3, 0, left);
    if (right) text(k, ox, oy, 306, y + 1, selected ? 3 : 4, 2, right);
}

void settings_draw(float k, float ox, float oy)
{
    if (screen == S_OFF) return;
    gfx_backdrop_ui(k, ox, oy);
    rect(k, ox, oy, 0, 0, 320, 28, 1);
    const char *title = screen == S_MAIN ? "Config" : screen == S_FILES ? "Find the ROM files" : screen == S_SC || screen == S_SCBIND ? "Item shortcuts" : "Buttons and keys";
    gfx_logo(ox + 8 * k, oy + 2 * k, 24 * k, 1);
    text(k, ox, oy, 38, 6, 5, 0, title);
    const char *hint = "A Choose  B Back";
    (void)hint;
    if (screen == S_MAIN) {
        int ids[CFG_COUNT + 4], n = main_rows(ids);
        for (int i = 0; i < SHOWN && scroll + i < n; i++) {
            int r = scroll + i, id = ids[r];
            if (id < 0) { row(k, ox, oy, i, id == M_PAD ? "Buttons and keys" : id == M_WIZ ? "Controller setup" : id == M_SC ? "Item shortcuts" : quit_label, NULL, r == cursor); continue; }
            char val[48], v[64];
            const char *lab = settings_cfg_row(id, val, sizeof val);
            snprintf(v, sizeof v, "< %s >", val);
            row(k, ox, oy, i, lab, v, r == cursor);
        }
        if (main_row(cursor) >= 0) text(k, ox, oy, 12, 32 + SHOWN * ROW_H - 1, 4, 0, settings_cfg_section(main_row(cursor)));
        hint = main_row(cursor) >= 0 ? "Left Right Change  B Back" : "A Choose  B Back";
    } else if (screen == S_SC || screen == S_SCBIND) {
        for (int i = 0; i < SHOWN && scroll + i < SC_COUNT + 1; i++) {
            int r = scroll + i;
            if (r == SC_COUNT) { row(k, ox, oy, i, "Back", NULL, r == cursor); continue; }
            char lab[48], val[64];
            snprintf(lab, sizeof lab, "%s%s", r >= SC_ZELDA_COUNT && r < SC_WEAPON_FIRST ? "Beam: " : "", smz_shortcuts[r].name);
            snprintf(val, sizeof val, "%s  /  %s", sc_key(r) != SDLK_UNKNOWN ? SDL_GetKeyName(sc_key(r)) : "-", sc_pad(r) >= 0 ? pad_code_name(sc_pad(r)) : "-");
            row(k, ox, oy, i, lab, val, r == cursor);
        }
        text(k, ox, oy, 12, 32 + SHOWN * ROW_H - 1, sc_msg[0] ? 5 : 4, 0, sc_msg[0] ? sc_msg : "Equips the item on Y, or turns the beam on or off");
        hint = "A Bind  L R Page  B Back";
        if (screen == S_SCBIND) {
            rect(k, ox, oy, 20, 80, 280, 80, 2);
            rect(k, ox, oy, 20, 80, 280, 3, 5);
            char msg[96];
            snprintf(msg, sizeof msg, "Press a key or a button for %s", smz_shortcuts[rebind_action].name);
            text(k, ox, oy, 160, 98, 3, 1, msg);
            text(k, ox, oy, 160, 122, 4, 1, "Delete clears it   Esc or wait to cancel");
            int left = (int)(rebind_until - SDL_GetTicks());
            if (left <= 0) screen = S_SC;
            else rect(k, ox, oy, 20, 154, 280.0f * left / 6000.0f, 6, 5);
        }
    } else if (screen == S_PAD || screen == S_REBIND) {
        for (int i = 0; i < SHOWN && scroll + i < PAD_ROWS; i++) {
            int r = scroll + i;
            char val[64];
            if (pad_keyed(r)) snprintf(val, sizeof val, "%s  /  %s", pad_key(r) != SDLK_UNKNOWN ? SDL_GetKeyName(pad_key(r)) : "-", pad_code_name(pad_code(r)));
            /* what each SNES button does in the two games, so "jump" is easy to find */
            static const char *const USE[8] = {"run, sword", "jump, action", "item cancel, item", "shoot, map", "aim down", "aim up", "pause, items", "switch weapon"};
            char label[64];
            if (r < 8) snprintf(label, sizeof label, "%s  %s", pad_action_name(r), USE[r]); else snprintf(label, sizeof label, "%s", r < PA_COUNT ? pad_action_name(r) : "");
            if (r < PA_COUNT) row(k, ox, oy, i, label, pad_keyed(r) ? val : pad_code_name(pad_code(r)), r == cursor);
            else row(k, ox, oy, i, r == PA_COUNT ? "Controller setup" : r == PA_COUNT + 1 ? "Item shortcuts" : r == PA_COUNT + 2 ? "Reset to defaults" : "Back", NULL, r == cursor);
        }
        if (sc_msg[0]) text(k, ox, oy, 12, 32 + SHOWN * ROW_H - 1, 5, 0, sc_msg);
        hint = "A Change  B Back";
        if (screen == S_REBIND) {
            rect(k, ox, oy, 20, 80, 280, 80, 2);
            rect(k, ox, oy, 20, 80, 280, 3, 5);
            char msg[96];
            int keyed = pad_keyed(rebind_action);
            snprintf(msg, sizeof msg, keyed ? "Press a key or a button for %s" : "Press the button for %s", pad_action_name(rebind_action));
            text(k, ox, oy, 160, 98, 3, 1, msg);
            text(k, ox, oy, 160, 122, 4, 1, keyed ? "Delete clears it   Esc or wait to cancel" : "Esc or wait to cancel");
            int left = (int)(rebind_until - SDL_GetTicks());
            if (left <= 0) screen = S_PAD;
            else rect(k, ox, oy, 20, 154, 280.0f * left / 6000.0f, 6, 5);
        }
    } else {
        char shown[60];
        int n = file_rows();
        for (int i = 0; i < SHOWN && scroll + i < n; i++) {
            int r = scroll + i;
            if (r == 0) row(k, ox, oy, i, "[ Use this folder ]", NULL, r == cursor);
            else if (r == 1) row(k, ox, oy, i, "..", NULL, r == cursor);
            else {
                const Entry *e = &entries[r - 2];
                snprintf(shown, sizeof shown, "%s%s", e->name, e->dir ? "/" : "");
                row(k, ox, oy, i, shown, NULL, r == cursor);
            }
        }
        size_t l = strlen(cwd);
        text(k, ox, oy, 12, 206, 4, 0, l > 44 ? cwd + l - 44 : cwd);
        hint = "A Open  L R Page  B Close";
    }
    help_bar_hint(k, ox, oy, hint);
}
