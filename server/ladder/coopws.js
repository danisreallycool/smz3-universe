// The co-op fast channel (docs/PLAN_COOP.md, docs/PLAN_COOP_OVERLAY.md): a WebSocket at /api/coop/ws that passes each
// player's pose, object, cell, torch and sound messages to the others in the same room, written on Node's http upgrade
// with no packages. Nothing is stored. MAX_MSG keeps seat + message within frame()'s one-byte length (125).
//   GET /api/coop/ws?token=<co-op token>[&echo=1]   echo=1 also sends every message back to its sender (latency checks)
// The token (coop.js) names the room and the player; the player must still be in it, and gets the seat they sit in. A message is binary, at most MAX_MSG bytes;
// the others receive it with the sender's seat in front.
'use strict';
const crypto = require('crypto');
const { net } = require('./limits');

const PATH = '/api/coop/ws';
const SEATS = 4, MAX_MSG = 124, PER_SEC = 120, PER_IP = 8, IDLE_MS = 60000, PING_MS = 25000;
const SOCKETS = 500, HIGH_WATER = 64 * 1024, CHECK_MS = 5000;
const GUID = '258EAFA5-E914-47DA-95CA-C5AB0DC85B11';
const rooms = new Map();   // room code -> Map(seat -> socket)
const perIp = new Map();   // limits.net block -> sockets
let total = 0, redis = null;
const K = s => 'smz3:coop:' + s;

// Same Redis as coop.js; {code, seat} of a player still in the room, or null.
async function seated(id, pid) {
  if (!redis) redis = require('./redis')({ host: process.env.SMZ3_REDIS_HOST || '127.0.0.1', port: Number(process.env.SMZ3_REDIS_PORT || 6379), db: Number(process.env.SMZ3_REDIS_DB || 5) });
  const s = await redis.cmd('GET', K('room:' + id)), room = s ? JSON.parse(s) : null;
  const me = room && Array.isArray(room.players) && room.players.find(p => p.pid === pid && !p.left);
  return me && Number.isInteger(me.seat) && me.seat >= 0 && me.seat < SEATS ? { code: String(room.code), seat: me.seat } : null;
}
function inTime(p) {
  let t;
  return Promise.race([p, new Promise((_, no) => { t = setTimeout(() => no(new Error('timeout')), CHECK_MS); })]).finally(() => clearTimeout(t));
}

// Drops a reader that stopped reading instead of buffering for it.
function put(socket, data) {
  if (socket.writableLength > HIGH_WATER) return socket.destroy();
  socket.write(data);
}

function frame(op, data) {
  const head = Buffer.from([0x80 | op, data.length]);   // our frames are always short: no extended lengths
  return Buffer.concat([head, data]);
}

function refuse(socket, code, text) {
  socket.end(`HTTP/1.1 ${code} ${text}\r\nConnection: close\r\nContent-Length: 0\r\n\r\n`);
}

// readToken(t) -> {id, pid} for a token coop.js signed, else null.
function attach(server, ipOf, readToken) {
  server.on('upgrade', async (req, socket) => {
    socket.on('error', () => {});   // before any refuse(): Node drops its own handler on upgrade
    const url = new URL(req.url, 'http://x');
    if (url.pathname !== PATH) return socket.destroy();
    const key = req.headers['sec-websocket-key'];
    const who = readToken(url.searchParams.get('token') || '');
    if ((req.headers.upgrade || '').toLowerCase() !== 'websocket' || !key) return refuse(socket, 400, 'Bad Request');
    if (!who) return refuse(socket, 403, 'Forbidden');
    const addr = ipOf(req);
    if (addr === null) return socket.destroy();
    const ip = net(addr);
    if ((perIp.get(ip) || 0) >= PER_IP) return refuse(socket, 429, 'Too Many Requests');
    if (total >= SOCKETS) return refuse(socket, 503, 'Service Unavailable');
    perIp.set(ip, (perIp.get(ip) || 0) + 1);   // held while Redis answers, so a burst cannot pass the caps
    total++;
    const release = () => {
      total--;
      const n = (perIp.get(ip) || 1) - 1;
      if (n > 0) perIp.set(ip, n); else perIp.delete(ip);
    };
    let ok;
    try { ok = await inTime(seated(who.id, who.pid)); } catch (e) { release(); return refuse(socket, 503, 'Service Unavailable'); }
    if (socket.destroyed) return release();
    if (!ok) { release(); return refuse(socket, 403, 'Forbidden'); }
    const room = ok.code, seat = ok.seat;
    const seats = rooms.get(room) || new Map();
    if (seats.has(seat)) seats.get(seat).destroy();   // the token's owner is back (a dropped link lingers until IDLE_MS)

    const accept = crypto.createHash('sha1').update(key + GUID).digest('base64');
    socket.write(`HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: ${accept}\r\n\r\n`);
    socket.setNoDelay(true);
    seats.set(seat, socket);
    rooms.set(room, seats);
    const echo = url.searchParams.get('echo') === '1';
    let buf = Buffer.alloc(0), heard = Date.now(), second = 0, count = 0, gone = false;

    const leave = () => {
      if (gone) return;
      gone = true;
      clearInterval(timer);
      if (seats.get(seat) === socket) seats.delete(seat);
      if (!seats.size && rooms.get(room) === seats) rooms.delete(room);
      release();
      socket.destroy();
    };
    const timer = setInterval(() => {
      if (Date.now() - heard > IDLE_MS) return leave();
      put(socket, frame(9, Buffer.alloc(0)));
    }, PING_MS);

    socket.on('data', chunk => {
      buf = Buffer.concat([buf, chunk]);
      while (buf.length >= 2) {
        const fin = buf[0] & 0x80, op = buf[0] & 0x0f, masked = buf[1] & 0x80, len = buf[1] & 0x7f;
        if (!fin || !masked || len > MAX_MSG) return leave();   // clients mask; no fragments, no long messages
        if (buf.length < 6 + len) return;
        const mask = buf.subarray(2, 6), data = Buffer.from(buf.subarray(6, 6 + len));
        for (let i = 0; i < len; i++) data[i] ^= mask[i & 3];
        buf = buf.subarray(6 + len);
        heard = Date.now();
        if (op === 8) return leave();
        if (op === 9) { put(socket, frame(10, data)); continue; }
        if (op !== 2) continue;   // text and pongs carry nothing here
        const now = Math.floor(heard / 1000);
        if (now !== second) { second = now; count = 0; }
        if (++count > PER_SEC) continue;
        const out = frame(2, Buffer.concat([Buffer.from([seat]), data]));
        for (const [s, other] of seats) if (s !== seat || echo) put(other, out);
      }
    });
    socket.on('close', leave);
    socket.on('error', leave);
  });
}

module.exports = { attach, PATH };
