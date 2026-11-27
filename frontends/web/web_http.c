/* Web build: HTTP for pc_online.c and pc_sync.c, which run the curl program on the PC. Here a synchronous XMLHttpRequest
 * (allowed in the worker threads the requests run on; it also works, blocking, on the main thread).
 * Requests to the known online hosts go through this page's own server (/net/<host>/...; see nginx.conf), because those
 * servers don't send the CORS headers a browser needs. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <emscripten.h>

/* Sends the request, keeps the reply in this thread's JS global, returns the HTTP status (-1: failed) and the length. */
EM_JS(int, web_http_send, (const char *method, const char *url, const char *headers, const uint8_t *body, int len, int *out_len), {
  var u = UTF8ToString(url);
  ['smz3-universe.duckdns.org', 'romm.cidwel.com'].forEach(function (h) {
    var p = 'https:' + String.fromCharCode(47, 47) + h;   /* no slashes in here: EM_JS mangles regex and URL literals */
    if (u === p || u.indexOf(p + '/') === 0) u = '/net/' + h + (u.slice(p.length) || '/');
  });
  var x = new XMLHttpRequest();
  try {
    x.open(UTF8ToString(method), u, false);
    x.overrideMimeType('text/plain; charset=x-user-defined');   /* bytes as they are */
    UTF8ToString(headers).split('\n').forEach(function (h) {
      var i = h.indexOf(':');
      if (i > 0) x.setRequestHeader(h.slice(0, i).trim(), h.slice(i + 1).trim());
    });
    x.send(body ? HEAPU8.slice(body, body + len) : null);   /* a copy: XHR won't take a view of shared memory */
  } catch (e) { globalThis.__smz3Reply = ''; HEAP32[out_len >> 2] = 0; return -1; }
  globalThis.__smz3Reply = x.responseText || '';
  HEAP32[out_len >> 2] = globalThis.__smz3Reply.length;
  return x.status ? x.status : -1;
});

EM_JS(void, web_http_copy, (uint8_t *dst, int n), {
  var t = globalThis.__smz3Reply;
  for (var i = 0; i < n; i++) HEAPU8[dst + i] = t.charCodeAt(i) & 255;
  globalThis.__smz3Reply = '';
});

/* The reply in a new buffer (NUL-terminated, caller frees). */
int web_http(const char *method, const char *url, const char *headers, const uint8_t *body, size_t len, uint8_t **out, size_t *out_len)
{
    int n = 0;
    int status = web_http_send(method, url, headers ? headers : "", body, (int)len, &n);
    uint8_t *o = malloc((size_t)n + 1);
    if (o) { web_http_copy(o, n); o[n] = 0; } else n = 0;
    *out = o;
    *out_len = (size_t)n;
    return status;
}
