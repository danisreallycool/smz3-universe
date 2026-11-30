/* smz3 coop-ping: the S1 measurement of docs/PLAN_COOP.md. Sends a 16-byte message 12 times a second to the co-op relay
 * in an echo room and prints the round trip of its own messages and how regularly a partner's arrive. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL.h>
#include "pc_online.h"
#include "../../core/net/smz3_ws.h"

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
