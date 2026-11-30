/* smz3 coop-ping: the S1 measurement of docs/PLAN_COOP.md. Sends a 16-byte message 12 times a second to the co-op relay
 * in an echo room and prints the round trip of its own messages and how regularly a partner's arrive. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL.h>
#include "pc_online.h"
#include "../../core/net/smz3_ws.h"
#include "../../core/coop/smz3_coop.h"
#include "pc_coop.h"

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
    const char *room = "s1-ping";
    int secs = 600, seat = 0, port;
    char host[128];
    server_host(online_server(), host, sizeof host, &port);
    for (int i = 0; i < argc; i++) {
        if (!strcmp(argv[i], "--room") && i + 1 < argc) room = argv[++i];
        else if (!strcmp(argv[i], "--secs") && i + 1 < argc) secs = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--seat") && i + 1 < argc) seat = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--host") && i + 1 < argc) server_host(argv[++i], host, sizeof host, &port);
        else { fprintf(stderr, "usage: smz3 coop-ping [--host H[:port]] [--room R] [--seat 0-3] [--secs N]\n"); return 2; }
    }
    if (secs < 1 || secs > 3600) secs = 600;

    char path[160], err[160];
    snprintf(path, sizeof path, "/api/coop/ws?room=%s&seat=%d&echo=1", room, seat);
    printf("ws://%s:%d%s for %d s\n", host, port, path, secs);
    smz3_ws *ws = smz3_ws_open(host, port, path, 5000, err, sizeof err);
    if (!ws) { fprintf(stderr, "coop-ping: %s\n", err); return 1; }

    uint16_t *rtt = malloc(MAX_SAMPLES * sizeof *rtt);
    int n = 0, partner_seat = -1, step = 1000 / RATE_HZ;
    uint32_t start = smz3_ws_ms(), next = start, sent = 0, partner = 0, last_partner = 0, worst_gap = 0, next_report = start + 10000;
    uint8_t msg[MSG_LEN], in[SMZ3_WS_MAX];
    while ((int)(smz3_ws_ms() - start) < secs * 1000) {
        uint32_t now = smz3_ws_ms();
        if ((int)(now - next) >= 0) {
            memset(msg, 0, sizeof msg);
            msg[0] = 'C'; msg[1] = 'P';
            put32(msg + 2, sent);
            put32(msg + 6, now);
            if (smz3_ws_send(ws, msg, sizeof msg) < 0) { fprintf(stderr, "coop-ping: connection lost\n"); break; }
            sent++;
            next += step;
        }
        int got;
        while ((got = smz3_ws_poll(ws, in, sizeof in)) > 0) {
            if (got < 1 + MSG_LEN || in[1] != 'C' || in[2] != 'P') continue;
            if (in[0] == seat) {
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
        if (got >= 1 + MSG_LEN && in[0] == seat && n < MAX_SAMPLES) rtt[n++] = (uint16_t)SDL_min(smz3_ws_ms() - get32(in + 7), 65535);
    report("total", sent, rtt, n, partner, worst_gap, partner_seat);
    smz3_ws_close(ws);
    free(rtt);
    return 0;
}

static SDL_mutex *cmu;
static SmzCoop co;
static uint8_t *co_rom;
static int co_where[5], co_shown;

/* The fast channel (/api/coop/ws): this player's pose 20 times a second, and each partner's latest, for the puppet
 * (tools/coop/puppet.asm). A message: x, y (words), layer, body frame (word), indoors, room or area (word), dark world,
 * shown; then the work RAM rows of the sword's and the shield's tiles (4 words, $0AC0-$0AC7) and the sword and shield
 * entries Link drew (a count, then x and y from Link, char, attributes, size bits each). The relay puts the sender's
 * seat in front. */
enum { POSE_LEN = 12, GEAR_MAX = 6, MSG_MAX = POSE_LEN + 9 + 5 * GEAR_MAX, POSE_MS = 50, POSE_STALE_MS = 1000 };
static char fast_room[8];
static int fast_on;                                   /* a run is on: the channel thread keeps connected */
static uint8_t pose_mine[MSG_MAX], pose_of[4][MSG_MAX];
static int mine_len, pose_len[4];
static uint32_t pose_at[4];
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
    memset(pose_at, 0, sizeof pose_at);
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

int coop_on(void) { lock(); int on = co.on; unlock(); return on; }

static int rd16(const uint8_t *w, int a) { return w[a] | w[a + 1] << 8; }
static void wr16(uint8_t *w, int a, int v) { w[a] = (uint8_t)v; w[a + 1] = (uint8_t)(v >> 8); }

/* This player's pose into pose_mine, and the partner sharing the room or area (the first one) into the puppet's block */
static void poses(uint8_t *w, size_t len)
{
    if (len < 0x18000) return;
    int module = w[0x10], shown = (module == 0x07 || module == 0x09 || module == 0x0B) && w[0x11] == 0;
    int indoors = w[0x1B] != 0, where = indoors ? rd16(w, 0xA0) : w[0x8A], dark = (w[0xF3CA] & 0x40) != 0;
    uint8_t *m = pose_mine;
    wr16(m, 0, rd16(w, 0x22)); wr16(m, 2, rd16(w, 0x20)); m[4] = w[0xEE];
    wr16(m, 5, rd16(w, 0x100) >> 1); m[7] = (uint8_t)indoors; wr16(m, 8, where); m[10] = (uint8_t)dark; m[11] = (uint8_t)shown;
    memcpy(m + POSE_LEN, w + 0xAC0, 8);   /* dma_source_addr_6/11 (sword), 7/12 (shield) */
    int n = 0, first = rd16(w, 0x352) >> 2;   /* Link's run in the OAM buffer */
    int lx = (uint8_t)(rd16(w, 0x22) - rd16(w, 0xE2)), ly = (uint8_t)(rd16(w, 0x20) - rd16(w, 0xE8));
    int body = 0;   /* a body entry came first: the gear after it is drawn behind the body (bit 7 of the size byte) */
    for (int k = 0; k < 12 && n < GEAR_MAX && first + k < 128; k++) {
        const uint8_t *e = w + 0x800 + (first + k) * 4;
        int ch = e[2], ext = w[0xA20 + first + k];
        int gear = (ch >= 0x05 && ch <= 0x08) || (ch >= 0x15 && ch <= 0x18);
        if (!gear && e[1] < 0xE0 && !(e[3] & 1) && ch < 0x20) body = 1;
        if (!gear || (e[3] & 1) || e[1] >= 0xE0 || (ext & 1)) continue;
        uint8_t *g = m + POSE_LEN + 9 + 5 * n++;
        g[0] = (uint8_t)(e[0] - lx); g[1] = (uint8_t)(e[1] - ly); g[2] = (uint8_t)ch; g[3] = e[3]; g[4] = (uint8_t)(ext | (body ? 0x80 : 0));
    }
    m[POSE_LEN + 8] = (uint8_t)n;
    mine_len = POSE_LEN + 9 + 5 * n;
    uint32_t now = smz3_ws_ms();
    int pick = -1;
    for (int s = 0; s < 4 && pick < 0; s++) {
        const uint8_t *p = pose_of[s];
        if (s == co.seat || !pose_at[s] || now - pose_at[s] > POSE_STALE_MS || !p[11] || !shown) continue;
        if (p[7] == indoors && rd16(p, 8) == where && (indoors || p[10] == dark)) pick = s;
    }
    if (pick < 0) { w[0x17700] = 0; return; }
    const uint8_t *p = pose_of[pick];
    wr16(w, 0x17710, rd16(p, 0)); wr16(w, 0x17712, rd16(p, 2)); w[0x17714] = p[4];
    wr16(w, 0x17716, rd16(p, 5)); w[0x17718] = (uint8_t)pick;
    /* the sword's tiles go to the follower's chars $24-$25/$34-$35, the shield's to the pushed block's $0C-$0D/$1C-$1D */
    int ng = pose_len[pick] >= POSE_LEN + 9 ? p[POSE_LEN + 8] : 0, flags = 0;
    if (ng > GEAR_MAX || pose_len[pick] < POSE_LEN + 9 + 5 * ng) ng = 0;
    memcpy(w + 0x17730, p + POSE_LEN, 8);
    int order[GEAR_MAX], nf = 0, o = 0;   /* the entries in front of the body first */
    for (int k = 0; k < ng; k++) if (!(p[POSE_LEN + 9 + 5 * k + 4] & 0x80)) order[o++] = k;
    nf = o;
    for (int k = 0; k < ng; k++) if (p[POSE_LEN + 9 + 5 * k + 4] & 0x80) order[o++] = k;
    for (int k = 0; k < ng; k++) {
        const uint8_t *g = p + POSE_LEN + 9 + 5 * order[k];
        int ch = g[2], sword = (ch & 0x0F) <= 0x06;
        flags |= sword ? 1 : 2;
        uint8_t *d = w + 0x17750 + 5 * k;
        d[0] = g[0]; d[1] = g[1]; d[2] = (uint8_t)(sword ? (ch & 0x10) + 0x24 + (ch & 0x0F) - 0x05 : (ch & 0x10) + 0x0C + (ch & 0x0F) - 0x07);
        d[3] = g[3]; d[4] = g[4];
    }
    w[0x17738] = (uint8_t)ng; w[0x17739] = (uint8_t)flags; w[0x1773A] = (uint8_t)nf;
    w[0x17700] = 0x07;
}

void coop_frame(uint8_t *wram, size_t len, const SmzTracker *t)
{
    lock();
    if (co.on && wram) { smz_coop_frame(&co, wram, len, t); smz_coop_where(wram, len, co_where); poses(wram, len); }
    unlock();
#ifdef __EMSCRIPTEN__
    fast_step();   /* the browser's socket never blocks: one step a frame */
#endif
}

/* The channel: connects once the seat is known, sends this player's pose every POSE_MS and files the partners' */
static void fast_step(void)
{
    static smz3_ws *ws;
    static uint32_t sent, retry;
    static char want[16];   /* room/seat the connection is for */
    {
        lock();
        int on = fast_on && co.on && co.seat >= 0 && fast_room[0];
        char key[16];
        snprintf(key, sizeof key, "%s/%d", fast_room, co.seat);
        uint8_t mine[MSG_MAX];
        int mlen = mine_len ? mine_len : POSE_LEN;
        memcpy(mine, pose_mine, (size_t)mlen);
        unlock();
        uint32_t now = smz3_ws_ms();
        if (ws && (!on || strcmp(key, want))) { smz3_ws_close(ws); ws = NULL; }
        if (!ws && on && now - retry > 3000) {
            retry = now;
            char host[128], path[96], err[96];
            int port;
            server_host(online_server(), host, sizeof host, &port);
            snprintf(path, sizeof path, "/api/coop/ws?room=%s&seat=%s", fast_room, strchr(key, '/') + 1);
            ws = smz3_ws_open(host, port, path, 5000, err, sizeof err);
            snprintf(want, sizeof want, "%s", key);
        }
        if (ws) {
            uint8_t in[SMZ3_WS_MAX];
            int n;
            while ((n = smz3_ws_poll(ws, in, sizeof in)) > 0)
                if (n >= POSE_LEN + 1 && n <= MSG_MAX + 1 && in[0] < 4) { lock(); memcpy(pose_of[in[0]], in + 1, (size_t)n - 1); pose_len[in[0]] = n - 1; pose_at[in[0]] = now ? now : 1; unlock(); }
            if (n < 0 || (now - sent >= POSE_MS && smz3_ws_send(ws, mine, (size_t)mlen) < 0)) { smz3_ws_close(ws); ws = NULL; }
            else if (now - sent >= POSE_MS) sent = now;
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

int coop_notice(char *out, size_t cap)
{
    lock();
    int fresh = co.on && co.notice_seq != co_shown;
    if (fresh) { co_shown = co.notice_seq; snprintf(out, cap, "%s", co.notice); }
    unlock();
    return fresh;
}
