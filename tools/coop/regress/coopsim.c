/* One co-op client without a window, for the regression runs (tools/coop/regress/README.md): the PC build's emulator and
 * the real co-op code (core/coop), driven by commands on stdin, one a line, answers on stdout. pair.py runs two of these
 * against a co-op server and plays the poll between them. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL.h>
#include "pc_emu.h"
#include "pc_gfx.h"
#include "pc_map.h"
#include "smz3_state.h"
#include "smz3_tracker.h"
#include "smz3_coop.h"
#include "smz3_cave.h"
#include "z3_rom.h"

static SmzCoop co;
static SmzTracker trk;
static SmzCave cave;
static int pad, sent, notice_seen;
static uint8_t *rom;
static size_t rom_len;
static char *states[8];
static size_t state_lens[8];

static uint8_t *readf(const char *p, size_t *n)
{
    FILE *f = fopen(p, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); *n = (size_t)ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc(*n);
    if (b && fread(b, 1, *n, f) != *n) { free(b); b = NULL; }
    fclose(f);
    return b;
}

static void frame(void)
{
    emu_set_pad(pad);
    emu_run_frame();
    size_t a, wl, sl;
    emu_take_audio(&a);
    uint8_t *w = (uint8_t *)emu_wram(&wl), *s = emu_sram(&sl);
    smz_tracker_tick(&trk, w, wl, s, sl, 16, 1);
    smz_coop_set_sram(&co, s, sl);
    smz_coop_frame(&co, w, wl, &trk);
    if (co.notice_seq != notice_seen) { notice_seen = co.notice_seq; printf("NOTICE %s\n", co.notice); }
}

static void shot(const char *path)
{
    int w, h, p;
    const uint32_t *pic = emu_picture(&w, &h, &p);
    SDL_Surface *sf = SDL_CreateRGBSurfaceWithFormatFrom((void *)pic, w, h, 32, p * 4, SDL_PIXELFORMAT_ARGB8888);
    SDL_SaveBMP(sf, path);
    SDL_FreeSurface(sf);
}

/* A command; returns 0 at "quit". */
static int command(char *line)
{
    char cmd[32] = "";
    int at = 0;
    if (sscanf(line, "%31s %n", cmd, &at) < 1 || cmd[0] == '#') return 1;
    char *arg = line + at;
    size_t wl;
    uint8_t *w = (uint8_t *)emu_wram(&wl);
    if (!strcmp(cmd, "quit")) return 0;
    else if (!strcmp(cmd, "run")) { int k = atoi(arg); for (int i = 0; i < k; i++) frame(); }
    else if (!strcmp(cmd, "pad")) pad = (int)strtol(arg, NULL, 0);
    else if (!strcmp(cmd, "press")) {   /* press BITS FRAMES: hold, then let go for 8 */
        int b = 0, f = 0;
        sscanf(arg, "%i %d", &b, &f);
        pad = b; for (int i = 0; i < f; i++) frame();
        pad = 0; for (int i = 0; i < 8; i++) frame();
    }
    else if (!strcmp(cmd, "poke")) { unsigned a, v; sscanf(arg, "%x %x", &a, &v); w[a] = (uint8_t)v; }
    else if (!strcmp(cmd, "poke16")) { unsigned a, v; sscanf(arg, "%x %x", &a, &v); w[a] = (uint8_t)v; w[a + 1] = (uint8_t)(v >> 8); }
    else if (!strcmp(cmd, "peek")) {   /* peek ADDR COUNT: PEEK ADDR b0 b1 ... in hex */
        unsigned a = 0, k = 1;
        sscanf(arg, "%x %x", &a, &k);
        printf("PEEK %05X", a);
        for (unsigned i = 0; i < k && a + i < wl; i++) printf(" %02X", w[a + i]);
        printf("\n");
    }
    else if (!strcmp(cmd, "shot")) shot(arg);
    else if (!strcmp(cmd, "state")) {   /* load a state file: state PATH */
        size_t n;
        char *b = (char *)readf(arg, &n);
        if (!b || emu_state_load(b, n)) printf("ERROR state %s\n", arg);
        free(b);
    }
    else if (!strcmp(cmd, "keep")) { int k = atoi(arg) & 7; free(states[k]); state_lens[k] = emu_state_size(); states[k] = malloc(state_lens[k]); emu_state_save(states[k], state_lens[k]); }
    else if (!strcmp(cmd, "back")) { int k = atoi(arg) & 7; if (states[k]) emu_state_load(states[k], state_lens[k]); }
    else if (!strcmp(cmd, "save")) {   /* save PATH: the emulator state to a file */
        size_t n = emu_state_size();
        char *b = malloc(n);
        FILE *f = fopen(arg, "wb");
        if (b && f && !emu_state_save(b, n)) fwrite(b, 1, n, f);
        if (f) fclose(f);
        free(b);
    }
    else if (!strcmp(cmd, "entrance")) {   /* as the overworld does on entering a door: fade out, then module 06 */
        int e = (int)strtol(arg, NULL, 0);
        w[0x10E] = (uint8_t)e; w[0x10F] = 0; w[0x10C] = 6; w[0x11] = 0; w[0xB0] = 0; w[0x10] = 0x0F;
    }
    else if (!strcmp(cmd, "seat")) { smz_coop_reset(&co, atoi(arg), 1, rom, rom_len); notice_seen = 0; }
    else if (!strcmp(cmd, "fields")) {   /* the poll's co-op fields, as the hosts send them: FIELDS {...} */
        static char out[16384];
        int where[5];
        smz_coop_where(w, wl, where);
        int k = snprintf(out, sizeof out, "{\"esince\":%lld,\"events\":", co.since);
        if (smz_coop_events_json(&co, out + k, sizeof out - k, &sent) < 0) { k += snprintf(out + k, sizeof out - k, "[]"); sent = 0; }
        else k += (int)strlen(out + k);
        snprintf(out + k, sizeof out - k, ",\"where\":{\"g\":%d,\"w\":%d,\"a\":%d,\"x\":%d,\"y\":%d}}", where[0], where[1], where[2], where[3], where[4]);
        printf("FIELDS %s\n", out);
    }
    else if (!strcmp(cmd, "answer")) {   /* the server's answer to that poll */
        smz_coop_sent(&co, sent);
        sent = 0;
        const char *o = strstr(arg, "\"rupees\":\"");
        if (o) co.rupees_shared = !strncmp(o + 10, "shared", 6);
        smz_coop_take_json(&co, arg);
    }
    else if (!strcmp(cmd, "ping")) { int x = 0, y = 0; sscanf(arg, "%d %d", &x, &y); smz_coop_ping(&co, x, y); }
    else if (!strcmp(cmd, "coop")) {   /* the co-op state the checks look at */
        printf("COOP seat %d since %lld nout %d ngive %d keys", co.seat, co.since, co.nout, co.ngive);
        for (int i = 0; i < SMZ_COOP_KEYS; i++) printf(" %d", co.key_room[i]);
        printf(" where");
        for (int s = 0; s < 4; s++) printf(" %d:%d,%d,%d,%d,%d", co.where_on[s], co.where[s][0], co.where[s][1], co.where[s][2], co.where[s][3], co.where[s][4]);
        printf(" pings");
        for (int s = 0; s < 4; s++) printf(" %d:%d,%d", co.ping_seq[s], co.ping_x[s], co.ping_y[s]);
        printf("\n");
    }
    else if (!strcmp(cmd, "cave")) {   /* cave PATH: Link's cave room drawn to a BMP; CAVE room slot quads */
        size_t vl;
        const uint8_t *v = emu_vram(&vl);
        int slot = smz_cave_capture(&cave, w, wl, v, vl);
        printf("CAVE %d %d %X\n", smz_cave_here(w, wl, NULL, NULL), slot, slot >= 0 ? cave.r[slot].quads : 0);
        if (slot >= 0 && *arg) {
            static uint32_t px[SMZ_CAVE_PX * SMZ_CAVE_PX];
            smz_cave_argb(&cave.r[slot], px);
            SDL_Surface *sf = SDL_CreateRGBSurfaceWithFormatFrom(px, SMZ_CAVE_PX, SMZ_CAVE_PX, 32, SMZ_CAVE_PX * 4, SDL_PIXELFORMAT_ARGB8888);
            SDL_SaveBMP(sf, arg);
            SDL_FreeSurface(sf);
        }
    }
    else if (!strcmp(cmd, "mapshot")) {   /* mapshot PATH: the PC tracker map, following the player, 400 x 300 */
        static SDL_Surface *sf;
        static SDL_Renderer *rr;
        static MapView mv;
        static SmzDiscovery dd;
        if (!sf) { sf = SDL_CreateRGBSurfaceWithFormat(0, 400, 300, 32, SDL_PIXELFORMAT_ARGB8888); rr = SDL_CreateSoftwareRenderer(sf); gfx_init(rr); map_view_init(&mv); }
        for (int i = 0; i < 16; i++) map_cave_tick();
        SDL_SetRenderDrawColor(rr, 40, 0, 40, 255);
        SDL_RenderClear(rr);
        map_draw(rr, &mv, (SDL_Rect){0, 0, 400, 300}, &trk, &dd, 0, NULL, w, wl, 0);
        SDL_RenderPresent(rr);
        SDL_SaveBMP(sf, arg);
    }
    else printf("ERROR unknown %s\n", cmd);
    printf("OK\n");
    fflush(stdout);
    return 1;
}

int main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "coopsim ROM [SRAM]  (commands on stdin)\n"); return 2; }
    rom = readf(argv[1], &rom_len);
    if (!rom) { fprintf(stderr, "no ROM %s\n", argv[1]); return 1; }
    if (z3_rom_coop_hooks(rom)) { fprintf(stderr, "the co-op hooks do not fit this ROM\n"); return 1; }
    z3_rom_update_checksum(rom);
    smz3_set_mode(1);
    if (emu_open(rom, rom_len, argv[1])) { fprintf(stderr, "emu_open failed\n"); return 1; }
    if (argc > 2) {
        size_t n, sl;
        uint8_t *sv = readf(argv[2], &n), *s = emu_sram(&sl);
        if (sv && s) memcpy(s, sv, n < sl ? n : sl);
        free(sv);
    }
    smz_tracker_reset(&trk, 0, 0, 0, 0);
    smz_coop_reset(&co, 0, 1, rom, rom_len);
    size_t cap = 0;
    char *line = NULL;
    printf("READY\n");
    fflush(stdout);
    while (getline(&line, &cap, stdin) > 0) {
        line[strcspn(line, "\n")] = 0;
        if (!command(line)) break;
    }
    free(line);
    return 0;
}
