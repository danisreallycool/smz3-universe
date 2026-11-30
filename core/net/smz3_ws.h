/* A small WebSocket client for the co-op fast channel (docs/PLAN_COOP.md): ws:// natively, binary messages of at most
 * SMZ3_WS_MAX bytes, non-blocking after the handshake. Builds on POSIX sockets, Winsock and the 3DS soc:u service (the
 * caller brings soc:u up first). In the browser it wraps the page's WebSocket, wss:// on port 443; there smz3_ws_open
 * returns at once and messages sent before the connection opens are dropped. */
#ifndef SMZ3_WS_H
#define SMZ3_WS_H
#include <stddef.h>
#include <stdint.h>

#define SMZ3_WS_MAX 125

typedef struct smz3_ws smz3_ws;

/* Connects to host:port and asks for path (with its query). Waits at most timeout_ms for the handshake.
 * NULL on failure, with the reason in err. */
smz3_ws *smz3_ws_open(const char *host, int port, const char *path, int timeout_ms, char *err, size_t errlen);
/* Sends one binary message; 0 when queued in the socket, -1 when the connection is gone. */
int smz3_ws_send(smz3_ws *ws, const void *data, size_t len);
/* Takes the next binary message that has arrived: its length (copied to out, cut to cap), 0 when none is waiting,
 * -1 when the connection is gone. Answers the server's pings on the way. */
int smz3_ws_poll(smz3_ws *ws, uint8_t *out, size_t cap);
void smz3_ws_close(smz3_ws *ws);
/* A monotonic clock in milliseconds, for timing messages. */
uint32_t smz3_ws_ms(void);

#endif
