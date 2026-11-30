#include "smz3_ws.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__EMSCRIPTEN__)
#include <emscripten.h>
#include <emscripten/websocket.h>

/* The browser's WebSocket: connecting finishes later, messages arrive in callbacks on this thread's event loop and
 * wait in a ring until smz3_ws_poll takes them. Port 443 means wss:// (an https page allows no other). */
#define RING 64

struct smz3_ws {
    EMSCRIPTEN_WEBSOCKET_T s;
    int open, dead;
    uint8_t msg[RING][SMZ3_WS_MAX];
    uint8_t len[RING];
    int head, count;
};

static EM_BOOL on_open(int type, const EmscriptenWebSocketOpenEvent *e, void *u) { (void)type; (void)e; ((smz3_ws *)u)->open = 1; return EM_TRUE; }
static EM_BOOL on_gone(int type, const void *e, void *u) { (void)type; (void)e; ((smz3_ws *)u)->dead = 1; return EM_TRUE; }
static EM_BOOL on_error(int type, const EmscriptenWebSocketErrorEvent *e, void *u) { return on_gone(type, e, u); }
static EM_BOOL on_close(int type, const EmscriptenWebSocketCloseEvent *e, void *u) { return on_gone(type, e, u); }

static EM_BOOL on_message(int type, const EmscriptenWebSocketMessageEvent *e, void *u)
{
    (void)type;
    smz3_ws *ws = u;
    if (e->isText || !e->numBytes || ws->count == RING) return EM_TRUE;   /* a full ring drops the newest */
    int slot = (ws->head + ws->count++) % RING;
    size_t n = e->numBytes < SMZ3_WS_MAX ? e->numBytes : SMZ3_WS_MAX;
    memcpy(ws->msg[slot], e->data, n);
    ws->len[slot] = (uint8_t)n;
    return EM_TRUE;
}

smz3_ws *smz3_ws_open(const char *host, int port, const char *path, int timeout_ms, char *err, size_t errlen)
{
    (void)timeout_ms;
    if (!emscripten_websocket_is_supported()) { snprintf(err, errlen, "no WebSocket in this browser"); return NULL; }
    char url[512];
    if (port == 443) snprintf(url, sizeof url, "wss://%s%s", host, path);
    else snprintf(url, sizeof url, "ws://%s:%d%s", host, port, path);
    smz3_ws *ws = calloc(1, sizeof *ws);
    if (!ws) { snprintf(err, errlen, "no memory"); return NULL; }
    EmscriptenWebSocketCreateAttributes a;
    emscripten_websocket_init_create_attributes(&a);
    a.url = url;
    a.createOnMainThread = EM_TRUE;
    ws->s = emscripten_websocket_new(&a);
    if (ws->s <= 0) { free(ws); snprintf(err, errlen, "cannot open %s", url); return NULL; }
    emscripten_websocket_set_onopen_callback(ws->s, ws, on_open);
    emscripten_websocket_set_onmessage_callback(ws->s, ws, on_message);
    emscripten_websocket_set_onerror_callback(ws->s, ws, on_error);
    emscripten_websocket_set_onclose_callback(ws->s, ws, on_close);
    return ws;
}

int smz3_ws_send(smz3_ws *ws, const void *data, size_t len)
{
    if (ws->dead || len > SMZ3_WS_MAX) return -1;
    if (!ws->open) return 0;   /* still connecting: this one is dropped, the next carries newer state anyway */
    return emscripten_websocket_send_binary(ws->s, (void *)data, (uint32_t)len) == EMSCRIPTEN_RESULT_SUCCESS ? 0 : -1;
}

int smz3_ws_poll(smz3_ws *ws, uint8_t *out, size_t cap)
{
    if (ws->count) {
        int n = ws->len[ws->head] < cap ? ws->len[ws->head] : (int)cap;
        memcpy(out, ws->msg[ws->head], n);
        ws->head = (ws->head + 1) % RING;
        ws->count--;
        return n;
    }
    return ws->dead ? -1 : 0;
}

void smz3_ws_close(smz3_ws *ws)
{
    if (!ws) return;
    emscripten_websocket_close(ws->s, 1000, "");
    emscripten_websocket_delete(ws->s);
    free(ws);
}

uint32_t smz3_ws_ms(void) { return (uint32_t)emscripten_get_now(); }

#else

#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET sock_t;
#define BAD_SOCK INVALID_SOCKET
#define sock_close closesocket
#define WOULD_BLOCK() (WSAGetLastError() == WSAEWOULDBLOCK)
#define IN_PROGRESS() (WSAGetLastError() == WSAEWOULDBLOCK)
#define poll WSAPoll
#else
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <unistd.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <time.h>
typedef int sock_t;
#define BAD_SOCK (-1)
#define sock_close close
#define WOULD_BLOCK() (errno == EAGAIN || errno == EWOULDBLOCK)
#define IN_PROGRESS() (errno == EINPROGRESS)
#endif
#if defined(__3DS__)
#include <3ds.h>
#endif

#ifdef MSG_NOSIGNAL
#define SEND_FLAGS MSG_NOSIGNAL
#else
#define SEND_FLAGS 0
#endif

struct smz3_ws {
    sock_t s;
    uint8_t rx[1024];
    size_t rxlen;
    uint8_t tx[2048];
    size_t txlen;
    int dead;
};

uint32_t smz3_ws_ms(void)
{
#if defined(_WIN32)
    return (uint32_t)GetTickCount64();
#elif defined(__3DS__)
    return (uint32_t)osGetTime();
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint32_t)(t.tv_sec * 1000u + t.tv_nsec / 1000000);
#endif
}

static int set_nonblocking(sock_t s)
{
#if defined(_WIN32)
    u_long on = 1;
    return ioctlsocket(s, FIONBIO, &on) == 0 ? 0 : -1;
#else
    int f = fcntl(s, F_GETFL, 0);
    return f < 0 || fcntl(s, F_SETFL, f | O_NONBLOCK) < 0 ? -1 : 0;
#endif
}

static int wait_for(sock_t s, short ev, int ms)
{
    struct pollfd p = {0};
    p.fd = s;
    p.events = ev;
    return poll(&p, 1, ms) > 0 && (p.revents & (ev | POLLERR | POLLHUP)) ? 1 : 0;
}

static void base64(const uint8_t *in, size_t n, char *out)
{
    static const char t[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t o = 0;
    for (size_t i = 0; i < n; i += 3) {
        uint32_t v = in[i] << 16 | (i + 1 < n ? in[i + 1] << 8 : 0) | (i + 2 < n ? in[i + 2] : 0);
        out[o++] = t[v >> 18 & 63];
        out[o++] = t[v >> 12 & 63];
        out[o++] = i + 1 < n ? t[v >> 6 & 63] : '=';
        out[o++] = i + 2 < n ? t[v & 63] : '=';
    }
    out[o] = 0;
}

static sock_t dial(const char *host, int port, int timeout_ms, char *err, size_t errlen)
{
    char service[8];
    snprintf(service, sizeof service, "%d", port);
    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET;   /* the 3DS has no IPv6 */
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host, service, &hints, &res) || !res) { snprintf(err, errlen, "cannot resolve %s", host); return BAD_SOCK; }
    sock_t s = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (s == BAD_SOCK) { freeaddrinfo(res); snprintf(err, errlen, "no socket"); return BAD_SOCK; }
#if defined(__3DS__)
    /* soc:u's non-blocking connect gives no reliable SO_ERROR: connect blocking, then switch */
    (void)timeout_ms;
    int ok = connect(s, res->ai_addr, res->ai_addrlen) == 0;
#else
    set_nonblocking(s);
    int ok = connect(s, res->ai_addr, (int)res->ai_addrlen) == 0;
    if (!ok && IN_PROGRESS() && wait_for(s, POLLOUT, timeout_ms)) {
        int e = 0;
        socklen_t el = sizeof e;
        ok = getsockopt(s, SOL_SOCKET, SO_ERROR, (char *)&e, &el) == 0 && e == 0;
    }
#endif
    freeaddrinfo(res);
    if (!ok) { sock_close(s); snprintf(err, errlen, "cannot connect to %s:%d", host, port); return BAD_SOCK; }
    set_nonblocking(s);
    int one = 1;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char *)&one, sizeof one);
    return s;
}

static int flush_tx(smz3_ws *ws)
{
    while (ws->txlen) {
        int n = (int)send(ws->s, (const char *)ws->tx, (int)ws->txlen, SEND_FLAGS);
        if (n < 0 && WOULD_BLOCK()) return 0;
        if (n <= 0) { ws->dead = 1; return -1; }
        memmove(ws->tx, ws->tx + n, ws->txlen - n);
        ws->txlen -= n;
    }
    return 0;
}

static int queue_frame(smz3_ws *ws, int op, const void *data, size_t len)
{
    if (ws->dead) return -1;
    if (len > SMZ3_WS_MAX) return -1;
    if (ws->txlen + 6 + len > sizeof ws->tx) return flush_tx(ws);   /* the line is jammed: drop this one */
    uint8_t *f = ws->tx + ws->txlen, mask[4];
    for (int i = 0; i < 4; i++) mask[i] = (uint8_t)rand();
    f[0] = 0x80 | op;
    f[1] = 0x80 | (uint8_t)len;   /* client frames are masked */
    memcpy(f + 2, mask, 4);
    for (size_t i = 0; i < len; i++) f[6 + i] = ((const uint8_t *)data)[i] ^ mask[i & 3];
    ws->txlen += 6 + len;
    return flush_tx(ws);
}

smz3_ws *smz3_ws_open(const char *host, int port, const char *path, int timeout_ms, char *err, size_t errlen)
{
#if defined(_WIN32)
    static int started;
    if (!started) { WSADATA d; started = WSAStartup(MAKEWORD(2, 2), &d) == 0; }
#endif
    srand(smz3_ws_ms() ^ (uint32_t)(uintptr_t)&err);
    sock_t s = dial(host, port, timeout_ms, err, errlen);
    if (s == BAD_SOCK) return NULL;
    smz3_ws *ws = calloc(1, sizeof *ws);
    if (!ws) { sock_close(s); snprintf(err, errlen, "no memory"); return NULL; }
    ws->s = s;

    uint8_t raw[16];
    char key[32], req[512];
    for (int i = 0; i < 16; i++) raw[i] = (uint8_t)rand();
    base64(raw, 16, key);
    int n = snprintf(req, sizeof req, "GET %s HTTP/1.1\r\nHost: %s\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                     "Sec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\n\r\n", path, host, key);
    if (n <= 0 || n >= (int)sizeof req) { smz3_ws_close(ws); snprintf(err, errlen, "path too long"); return NULL; }
    memcpy(ws->tx, req, n);
    ws->txlen = n;

    /* The answer's headers; whatever follows them is already the first frames */
    uint32_t end = smz3_ws_ms() + timeout_ms;
    char *head_end = NULL;
    while (!head_end) {
        if (flush_tx(ws) < 0) break;
        int left = (int)(end - smz3_ws_ms());
        if (left <= 0) break;
        if (!wait_for(s, POLLIN, left > 100 ? 100 : left)) continue;
        int r = (int)recv(s, (char *)ws->rx + ws->rxlen, (int)(sizeof ws->rx - 1 - ws->rxlen), 0);
        if (r < 0 && WOULD_BLOCK()) continue;
        if (r <= 0) break;
        ws->rxlen += r;
        ws->rx[ws->rxlen] = 0;
        head_end = strstr((char *)ws->rx, "\r\n\r\n");
        if (!head_end && ws->rxlen >= sizeof ws->rx - 1) break;
    }
    if (!head_end || strncmp((char *)ws->rx, "HTTP/1.1 101", 12)) {
        if (head_end || ws->rxlen) {
            char *eol = strstr((char *)ws->rx, "\r\n");
            if (eol) *eol = 0;
            snprintf(err, errlen, "refused: %.60s", (char *)ws->rx);
        } else snprintf(err, errlen, "no answer from %s:%d", host, port);
        smz3_ws_close(ws);
        return NULL;
    }
    size_t used = (size_t)(head_end + 4 - (char *)ws->rx);
    memmove(ws->rx, ws->rx + used, ws->rxlen - used);
    ws->rxlen -= used;
    return ws;
}

int smz3_ws_send(smz3_ws *ws, const void *data, size_t len)
{
    return queue_frame(ws, 2, data, len);
}

int smz3_ws_poll(smz3_ws *ws, uint8_t *out, size_t cap)
{
    if (ws->dead) return -1;
    if (flush_tx(ws) < 0) return -1;
    for (;;) {
        /* A whole frame already here? Server frames are unmasked. */
        if (ws->rxlen >= 2) {
            int op = ws->rx[0] & 0x0f;
            size_t len = ws->rx[1] & 0x7f, head = 2;
            if (ws->rx[1] & 0x80) { ws->dead = 1; return -1; }
            if (len == 126) {
                if (ws->rxlen < 4) goto more;
                len = (size_t)ws->rx[2] << 8 | ws->rx[3];
                head = 4;
            } else if (len == 127 || len > sizeof ws->rx - 4) { ws->dead = 1; return -1; }
            if (ws->rxlen < head + len) goto more;
            uint8_t *p = ws->rx + head;
            int got = 0;
            if (op == 2) {
                got = (int)(len < cap ? len : cap);
                memcpy(out, p, got);
            } else if (op == 9) {
                queue_frame(ws, 10, p, len);
            } else if (op == 8) {
                ws->dead = 1;
            }
            memmove(ws->rx, ws->rx + head + len, ws->rxlen - head - len);
            ws->rxlen -= head + len;
            if (ws->dead) return -1;
            if (op == 2 && got) return got;
            continue;
        }
    more:;
        int r = (int)recv(ws->s, (char *)ws->rx + ws->rxlen, (int)(sizeof ws->rx - ws->rxlen), 0);
        if (r < 0 && WOULD_BLOCK()) return 0;
        if (r <= 0) { ws->dead = 1; return -1; }
        ws->rxlen += r;
    }
}

void smz3_ws_close(smz3_ws *ws)
{
    if (!ws) return;
    if (!ws->dead) { queue_frame(ws, 8, NULL, 0); }
    sock_close(ws->s);
    free(ws);
}

#endif
