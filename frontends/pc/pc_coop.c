/* smz3 coop-ping: the S1 measurement of docs/PLAN_COOP.md. Sends a 16-byte message 12 times a second to the co-op relay
 * in an echo room and prints the round trip of its own messages and how regularly a partner's arrive. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL.h>
#include "pc_online.h"
#include "../../core/net/smz3_ws.h"
#include "../../core/coop/smz3_coop.h"
#include "../../core/coop/smz3_coop_pose.h"
#include "../../core/smz3_state.h"
#include "pc_coop.h"
#include "pc_race.h"

#define RATE_HZ 12
#define MSG_LEN 16
#define MAX_SAMPLES (RATE_HZ * 3600)

static void put32(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }
static uint32_t get32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static int by_value(const void *a, const void *b) { return *(const uint16_t *)a - *(const uint16_t *)b; }

/* host[:port] from the online server's address, for ws:// on port 80 by default */
static void server_host(const char *url, char *host, size_t cap, int *port)
{
    const char *p = strstr(url, "://");
    p = p ? p + 3 : url;
    snprintf(host, cap, "%s", p);
    host[strcspn(host, "/")] = 0;
    char *colon = strchr(host, ':');
    *port = 80;
    if (colon) { *port = atoi(colon + 1); *colon = 0; }
}

static void report(const char *when, uint32_t sent, uint16_t *rtt, int n, uint32_t partner, uint32_t worst_gap, int partner_seat)
{
    if (!n) { printf("%s sent %u, no echo yet\n", when, sent); return; }
    uint16_t *s = malloc(n * sizeof *s);
    memcpy(s, rtt, n * sizeof *s);
    qsort(s, n, sizeof *s, by_value);
    unsigned long sum = 0;
    for (int i = 0; i < n; i++) sum += s[i];
    printf("%s sent %u echoed %d (lost %u) rtt ms min %u avg %lu p50 %u p95 %u p99 %u max %u", when, sent, n,
           sent - n, s[0], sum / n, s[n / 2], s[n * 95 / 100], s[n * 99 / 100], s[n - 1]);
    if (partner_seat >= 0) printf(" | seat %d: %u msgs, longest gap %u ms", partner_seat, partner, worst_gap);
    printf("\n");
    fflush(stdout);
    free(s);
}

int cmd_coop_ping(int argc, char **argv)
{
    const char *token = "";
    int secs = 600, port;
    char host[128];
    server_host(online_server(), host, sizeof host, &port);
    for (int i = 0; i < argc; i++) {
        if (!strcmp(argv[i], "--token") && i + 1 < argc) token = argv[++i];
        else if (!strcmp(argv[i], "--secs") && i + 1 < argc) secs = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--host") && i + 1 < argc) server_host(argv[++i], host, sizeof host, &port);
        else { fprintf(stderr, "usage: smz3 coop-ping --token T [--host H[:port]] [--secs N]   (T: a co-op room token, from /api/coop/create or join)\n"); return 2; }
    }
    if (!token[0]) { fprintf(stderr, "coop-ping: --token is needed\n"); return 2; }
    if (secs < 1 || secs > 3600) secs = 600;

    char path[256], err[160];
    snprintf(path, sizeof path, "/api/coop/ws?token=%s&echo=1", token);
    printf("ws://%s:%d%s for %d s\n", host, port, path, secs);
    smz3_ws *ws = smz3_ws_open(host, port, path, 5000, err, sizeof err);
    if (!ws) { fprintf(stderr, "coop-ping: %s\n", err); return 1; }

    uint16_t *rtt = malloc(MAX_SAMPLES * sizeof *rtt);
    int n = 0, partner_seat = -1, step = 1000 / RATE_HZ;
    uint32_t start = smz3_ws_ms(), next = start, sent = 0, partner = 0, last_partner = 0, worst_gap = 0, next_report = start + 10000;
    uint8_t msg[MSG_LEN], in[SMZ3_WS_MAX];
    uint32_t mark = start ^ (uint32_t)(uintptr_t)&msg;   /* tells this program's echoes from a partner's messages */
    while ((int)(smz3_ws_ms() - start) < secs * 1000) {
        uint32_t now = smz3_ws_ms();
        if ((int)(now - next) >= 0) {
            memset(msg, 0, sizeof msg);
            msg[0] = 'C'; msg[1] = 'P';
            put32(msg + 2, sent);
            put32(msg + 6, now);
            put32(msg + 10, mark);
            if (smz3_ws_send(ws, msg, sizeof msg) < 0) { fprintf(stderr, "coop-ping: connection lost\n"); break; }
            sent++;
            next += step;
        }
        int got;
        while ((got = smz3_ws_poll(ws, in, sizeof in)) > 0) {
            if (got < 1 + MSG_LEN || in[1] != 'C' || in[2] != 'P') continue;
            if (get32(in + 11) == mark) {
                if (n < MAX_SAMPLES) rtt[n++] = (uint16_t)SDL_min(smz3_ws_ms() - get32(in + 7), 65535);
            } else {
                partner_seat = in[0];
                uint32_t t = smz3_ws_ms();
                if (partner++ && t - last_partner > worst_gap) worst_gap = t - last_partner;
                last_partner = t;
            }
        }
        if (got < 0) { fprintf(stderr, "coop-ping: connection lost\n"); break; }
        if ((int)(now - next_report) >= 0) {
            char when[16];
            snprintf(when, sizeof when, "[%3us]", (now - start) / 1000);
            report(when, sent, rtt, n, partner, worst_gap, partner_seat);
            next_report += 10000;
        }
        SDL_Delay(2);
    }
    SDL_Delay(500);   /* the last echoes */
    int got;
    while ((got = smz3_ws_poll(ws, in, sizeof in)) > 0)
        if (got >= 1 + MSG_LEN && get32(in + 11) == mark && n < MAX_SAMPLES) rtt[n++] = (uint16_t)SDL_min(smz3_ws_ms() - get32(in + 7), 65535);
    report("total", sent, rtt, n, partner, worst_gap, partner_seat);
    smz3_ws_close(ws);
    free(rtt);
    return 0;
}

static SDL_mutex *cmu;
static SmzCoop co;
static uint8_t *co_rom;
static int co_where[5], co_shown;

/* The fast channel (/api/coop/ws) for the puppets: core/coop/smz3_coop_pose.h */
static char fast_room[8];
static int fast_on;                                   /* a run is on: the channel thread keeps connected */
static uint8_t pose_mine[SMZ_POSE_MAX];
static int mine_len;
static SmzPoses poses_of;
#ifndef __EMSCRIPTEN__
static SDL_Thread *fast_thread;
#endif

static void lock(void) { if (!cmu) cmu = SDL_CreateMutex(); SDL_LockMutex(cmu); }
static void unlock(void) { SDL_UnlockMutex(cmu); }

static int fast_loop(void *arg);
static void fast_step(void);

void coop_begin(const uint8_t *rom, size_t len, const char *room)
{
    lock();
    snprintf(fast_room, sizeof fast_room, "%s", room ? room : "");
    smz_pose_reset(&poses_of);
    fast_on = 1;
#ifndef __EMSCRIPTEN__
    if (!fast_thread) fast_thread = SDL_CreateThread(fast_loop, "coop-fast", NULL);
#endif
    free(co_rom);
    co_rom = malloc(len);
    if (co_rom) memcpy(co_rom, rom, len);
    smz_coop_reset(&co, -1, 1, co_rom, co_rom ? len : 0);   /* the seat and the room's rupee rule come with the first poll */
    co.on = co_rom != NULL;
    co_shown = 0;
    memset(co_where, 0, sizeof co_where);
    unlock();
}

void coop_end(void)
{
    lock();
    co.on = 0;
    fast_on = 0;
    free(co_rom);
    co_rom = NULL;
    co.rom = NULL;
    unlock();
}

void coop_ping(int x, int y)
{
    static Uint32 last;
    Uint32 now = SDL_GetTicks();
    if (last && now - last < 1000) return;
    last = now;
    lock();
    if (co.on && smz3_z3_alone()) smz_coop_ping(&co, x, y);
    unlock();
}

int coop_pings(int seat[4], int x[4], int y[4], int age[4])
{
    static int seen[4];
    static Uint32 when[4];
    Uint32 now = SDL_GetTicks();
    int n = 0;
    lock();
    for (int s = 0; co.on && s < 4; s++) {
        if (!co.ping_seq[s]) { seen[s] = 0; continue; }   /* a new run starts with none */
        if (co.ping_seq[s] != seen[s]) { seen[s] = co.ping_seq[s]; when[s] = now; }
        if (!seen[s] || now - when[s] >= COOP_PING_MS) continue;
        seat[n] = s; x[n] = co.ping_x[s]; y[n] = co.ping_y[s]; age[n++] = (int)(now - when[s]);
    }
    unlock();
    return n;
}

int coop_partners(int seat[3], char letter[3], int where[3][5])
{
    int n = 0;
    lock();
    for (int s = 0; co.on && s < 4 && n < 3; s++) {
        if (s == co.seat || !co.where_on[s]) continue;
        seat[n] = s;
        letter[n] = (char)('1' + s);   /* the seat's number, as over the partner in the game */
        memcpy(where[n++], co.where[s], sizeof co.where[s]);
    }
    unlock();
    return n;
}

void coop_set_sram(uint8_t *sram, size_t len) { lock(); smz_coop_set_sram(&co, sram, len); unlock(); }

int coop_on(void) { lock(); int on = co.on; unlock(); return on; }

void coop_frame(uint8_t *wram, size_t len, const SmzTracker *t)
{
    lock();
    if (co.on && wram) {
        smz_coop_frame(&co, wram, len, t);
        smz_coop_where(wram, len, co_where);
        if (smz3_z3_alone()) {   /* Link's puppet, in ALttP alone only: SMZ3's ROM has no puppet code, and $7F is SM's while it runs */
            int n = smz_pose_mine(wram, len, pose_mine);
            if (n) mine_len = n;
            smz_pose_apply(&poses_of, wram, len, co.seat, smz3_ws_ms());
        }
    }
    unlock();
#ifdef __EMSCRIPTEN__
    fast_step();   /* the browser's socket never blocks: one step a frame */
#endif
}

/* The channel: connects once the seat is known, sends this player's pose every SMZ_POSE_MS and files the partners' */
static void fast_step(void)
{
    static smz3_ws *ws;
    static uint32_t sent, retry;
    static char want[128];   /* the token and seat the connection is for */
    {
        char tok[100];
        race_token(tok, sizeof tok);   /* the co-op room's token: the server seats the channel from it */
        lock();
        int on = fast_on && co.on && co.seat >= 0 && fast_room[0] && tok[0];
        char key[128];
        snprintf(key, sizeof key, "%s/%d", tok, co.seat);
        uint8_t mine[SMZ_POSE_MAX];
        int mlen = mine_len ? mine_len : SMZ_POSE_LEN;
        memcpy(mine, pose_mine, (size_t)mlen);
        unlock();
        uint32_t now = smz3_ws_ms();
        if (ws && (!on || strcmp(key, want))) { smz3_ws_close(ws); ws = NULL; }
        if (!ws && on && now - retry > 3000) {
            retry = now;
            char host[128], path[160], err[96];
            int port;
            server_host(online_server(), host, sizeof host, &port);
            snprintf(path, sizeof path, "/api/coop/ws?token=%s", tok);
            ws = smz3_ws_open(host, port, path, 5000, err, sizeof err);
            snprintf(want, sizeof want, "%s", key);
        }
        if (ws) {
            uint8_t in[SMZ3_WS_MAX];
            int n;
            while ((n = smz3_ws_poll(ws, in, sizeof in)) > 0)
                { lock(); smz_pose_in(&poses_of, in, n, now); unlock(); }
            if (n < 0 || (now - sent >= SMZ_POSE_MS && smz3_ws_send(ws, mine, (size_t)mlen) < 0)) { smz3_ws_close(ws); ws = NULL; }
            else if (now - sent >= SMZ_POSE_MS) sent = now;
        }
    }
}

static int fast_loop(void *arg)
{
    (void)arg;
    for (;;) { fast_step(); SDL_Delay(10); }
    return 0;
}

void coop_poll_fields(char *out, size_t cap, int *count)
{
    lock();
    *count = 0;
    int k = snprintf(out, cap, "\"esince\":%lld,\"events\":", co.on ? co.since : 0LL);
    if (!co.on || smz_coop_events_json(&co, out + k, cap - k, count) < 0) { k += snprintf(out + k, cap - k, "[]"); *count = 0; }
    else k += (int)strlen(out + k);
    if (co.on) snprintf(out + k, cap - k, ",\"where\":{\"g\":%d,\"w\":%d,\"a\":%d,\"x\":%d,\"y\":%d}", co_where[0], co_where[1], co_where[2], co_where[3], co_where[4]);
    unlock();
}

void coop_poll_done(int count, const char *answer)
{
    lock();
    if (co.on) {
        smz_coop_sent(&co, count);
        const char *o = strstr(answer, "\"rupees\":\"");   /* the room's options: rupees shared or each player's own */
        if (o) co.rupees_shared = !strncmp(o + 10, "shared", 6);
        smz_coop_take_json(&co, answer);
    }
    unlock();
}

int coop_players(char *out, size_t cap)
{
    lock();
    int n = co.on ? smz_coop_players(&co, out, cap) : 0;
    unlock();
    return n;
}

int coop_notice(char *out, size_t cap, const char **icon)
{
    lock();
    int fresh = co.on && co.notice_seq != co_shown;
    if (fresh) { co_shown = co.notice_seq; snprintf(out, cap, "%s", co.notice); *icon = co.notice_icon; }
    unlock();
    return fresh;
}
