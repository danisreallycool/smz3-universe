/* Discord activity through the local IPC (docs/PLAN_COOP_OVERLAY.md, phase 5): a socket discord-ipc-N on Linux and
 * macOS, a named pipe on Windows. Each frame is op (u32 LE), length (u32 LE) and JSON: op 0 the handshake, op 1 a
 * command. Nothing blocks: a missing Discord is retried every RETRY_MS, a failed write drops the link. */
#include "pc_discord.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#ifndef SMZ3_DISCORD_APP
#define SMZ3_DISCORD_APP "1578061158735417394"   /* the Discord application "SMZ3 Universe"; empty leaves the activity off */
#endif

int discord_available(void)
{
#ifdef __EMSCRIPTEN__
    return 0;
#else
    return SMZ3_DISCORD_APP[0] != 0;
#endif
}

#ifdef __EMSCRIPTEN__
void discord_activity(int on, const char *details, const char *state, int party, int party_max) { (void)on; (void)details; (void)state; (void)party; (void)party_max; }
void discord_close(void) {}
#else

#ifdef _WIN32
#include <windows.h>
static HANDLE pipe_h = INVALID_HANDLE_VALUE;
#define LINKED (pipe_h != INVALID_HANDLE_VALUE)
#else
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0   /* macOS: SO_NOSIGPIPE on the socket instead */
#endif
static int sock = -1;
#define LINKED (sock >= 0)
#endif

enum { RETRY_MS = 15000, MIN_GAP_MS = 4000 };
static uint32_t last_try, last_sent;
static int ready;        /* Discord answered the handshake (its READY): commands may go */
static char sent[512];   /* the activity last sent ("" for cleared) */
static int nonce;
static time_t started;

static uint32_t now_ms(void)
{
#ifdef _WIN32
    return GetTickCount();
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
#endif
}

static void unlink_ipc(void)
{
#ifdef _WIN32
    if (LINKED) CloseHandle(pipe_h);
    pipe_h = INVALID_HANDLE_VALUE;
#else
    if (LINKED) close(sock);
    sock = -1;
#endif
    sent[0] = 0;
    ready = 0;
}

static int put(const void *p, int n)
{
#ifdef _WIN32
    DWORD w = 0;
    return WriteFile(pipe_h, p, (DWORD)n, &w, NULL) && (int)w == n;
#else
    return send(sock, p, (size_t)n, MSG_NOSIGNAL) == n;
#endif
}

static int frame(uint32_t op, const char *json)
{
    uint32_t n = (uint32_t)strlen(json);
    uint8_t h[8] = {op, op >> 8, op >> 16, op >> 24, n, n >> 8, n >> 16, n >> 24};
    if (put(h, 8) && put(json, (int)n)) return 1;
    unlink_ipc();
    return 0;
}

/* Reads and drops what Discord sent back; a closed link is dropped. */
static void drain(void)
{
    char buf[1024];
#ifdef _WIN32
    DWORD avail = 0, got = 0;
    while (LINKED) {
        if (!PeekNamedPipe(pipe_h, NULL, 0, NULL, &avail, NULL)) { unlink_ipc(); return; }
        if (!avail) return;
        if (!ReadFile(pipe_h, buf, avail < sizeof buf ? avail : sizeof buf, &got, NULL)) { unlink_ipc(); return; }
        if (got) ready = 1;
    }
#else
    while (LINKED) {
        ssize_t r = recv(sock, buf, sizeof buf, MSG_DONTWAIT);
        if (r > 0) { ready = 1; continue; }
        if (r == 0 || (errno != EAGAIN && errno != EWOULDBLOCK)) unlink_ipc();
        return;
    }
#endif
}

static int try_link(void)
{
    for (int i = 0; i < 10 && !LINKED; i++) {
#ifdef _WIN32
        char name[64];
        snprintf(name, sizeof name, "\\\\.\\pipe\\discord-ipc-%d", i);
        pipe_h = CreateFileA(name, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
#else
        static const char *const ENVS[] = {"XDG_RUNTIME_DIR", "TMPDIR", "TMP", "TEMP"};
        const char *dirs[8];
        int nd = 0;
        for (int e = 0; e < 4; e++) { const char *d = getenv(ENVS[e]); if (d && *d) dirs[nd++] = d; }
        dirs[nd++] = "/tmp";
        for (int d = 0; d < nd && !LINKED; d++) {
            static const char *const SUB[] = {"", "app/com.discordapp.Discord/", "snap.discord/"};   /* plain, Flatpak, Snap */
            for (int s = 0; s < 3 && !LINKED; s++) {
                struct sockaddr_un a;
                memset(&a, 0, sizeof a);
                a.sun_family = AF_UNIX;
                if (snprintf(a.sun_path, sizeof a.sun_path, "%s/%sdiscord-ipc-%d", dirs[d], SUB[s], i) >= (int)sizeof a.sun_path) continue;
                int fd = socket(AF_UNIX, SOCK_STREAM, 0);
                if (fd < 0) return 0;
                if (connect(fd, (struct sockaddr *)&a, sizeof a) == 0) {
                    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
#ifdef SO_NOSIGPIPE
                    int one = 1;
                    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
                    sock = fd;
                }
                else close(fd);
            }
        }
#endif
    }
    if (!LINKED) return 0;
    char hello[96];
    snprintf(hello, sizeof hello, "{\"v\":1,\"client_id\":\"%s\"}", SMZ3_DISCORD_APP);
    return frame(0, hello);
}

static void esc(char *out, size_t cap, const char *s)
{
    size_t o = 0;
    for (; *s && o + 7 < cap; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') { out[o++] = '\\'; out[o++] = (char)c; }
        else if (c >= 0x20) out[o++] = (char)c;
    }
    out[o] = 0;
}

static int pid(void)
{
#ifdef _WIN32
    return (int)GetCurrentProcessId();
#else
    return (int)getpid();
#endif
}

static int set_activity(const char *act)
{
    char cmd[768];
    snprintf(cmd, sizeof cmd, "{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":%d%s%s},\"nonce\":\"%d\"}", pid(), act[0] ? ",\"activity\":" : "", act, ++nonce);
    if (!frame(1, cmd)) return 0;
    snprintf(sent, sizeof sent, "%s", act);
    return 1;
}

void discord_activity(int on, const char *details, const char *state, int party, int party_max)
{
    if (!SMZ3_DISCORD_APP[0]) return;
    uint32_t now = now_ms();
    if (!LINKED) {
        if (!on || now - last_try < RETRY_MS) return;
        last_try = now;
        if (!try_link()) return;
    }
    drain();
    if (!LINKED || !ready) return;
    char want[512] = "";
    if (on) {
        char d[128], s[128];
        esc(d, sizeof d, details ? details : "");
        esc(s, sizeof s, state ? state : "");
        if (!started) started = time(NULL);
        int n = snprintf(want, sizeof want, "{\"details\":\"%s\",\"state\":\"%s\",\"timestamps\":{\"start\":%lld}", d, s, (long long)started);
        if (party > 0 && party_max >= party) n += snprintf(want + n, sizeof want - n, ",\"party\":{\"size\":[%d,%d]}", party, party_max);
        snprintf(want + n, sizeof want - n, ",\"assets\":{\"large_image\":\"logo\",\"large_text\":\"SMZ3 Universe\"}}");
    } else started = 0;
    if (!strcmp(want, sent) || now - last_sent < MIN_GAP_MS) return;
    if (set_activity(want)) last_sent = now;
}

void discord_close(void)
{
    if (LINKED && ready && sent[0]) set_activity("");
    unlink_ipc();
    last_try = 0;
}
#endif
