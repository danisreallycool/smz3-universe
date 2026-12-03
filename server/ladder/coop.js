// Online co-op (docs/PLAN_COOP.md, phase 1): up to 4 players on one seed sharing their progress. Rooms live in Redis.
//   POST /api/coop/create {install, player, country, version, game, public?, share?}   -> {token, id, code}; game z3, sm or
//                                                   smz3 (none: smz3); share as in start
//   GET  /api/coop/open?game=z3   -> {rooms: [{code, format, size, players, creator}]}: public rooms with a free seat and
//                                     someone in them lately, started ones too (a player can join a run at any time)
//   POST /api/coop/join   {install, player, country, version, code, game}      -> {token, id, code}
//   POST /api/coop/start  {token, rupees?, ammo?, share?}   creator: makes the seed; rupees 'shared' (default) or 'own',
//                                                   ammo (bombs, arrows) 'own' (default) or 'shared', share 'all' (default)
//                                                   or 'none' (race mode: the players see each other, nothing is shared)
//   POST /api/coop/poll   {token, since, esince, events, where, me?}   -> {now, room, you, seat, seq, log, events} or, when esince
//                                                   is too old, {.., state} instead of events; at most EVENTS_OUT events,
//                                                   seq then the last one's so the next poll goes on from it
//   POST /api/coop/leave  {token}
//   POST /api/coop/look   {token, link, tunic, ready}   the look picked in the room (link: the Link sprite's name) and whether
//                                                   the player is ready; start makes everyone in the room ready, and one who
//                                                   joins a running room plays once ready
//   POST /api/coop/sprite?token=   body: the player's Link block (SPRITE_LEN bytes) in base64, the one its run was built with
//   GET  /api/coop/sprite?token=&seat=   -> that seat's block in base64 (text), 404 when it sent none
// me: {tunic, label}: tunic 0 for the sprite's own colours, else 0x8000 | a BGR555 colour; label whether the name shows
// over the player's head. A player's sprite is the hash of the block it sent (empty before it sends one); view() carries all three.
// Events a client sends (at most EVENTS_PER_POLL a poll):
//   {t:'loc', l}            one of its locations became cleared; a location already in the room's set goes no further
//   {t:'flag', o, m}        bits m (1-255) set at offset o of the ALttP save block (0-0x4FF): OR into the room's flags
//   {t:'key', i, d, c}      small keys of dungeon i (0-14, 14 the generic count): d = +1 or -1 with cause c (a key
//                           source or a door, at most 24 chars); the room keeps count = start + got - spent and sends it
//   {t:'rup', d}            rupees gained (+) or spent (-), shared only when the room shares rupees
//   {t:'ping', x, y}        a mark on the tracker map;  {t:'die'}  the player's Link died (a notice for the others)
// The room's log: {seq, seat, kind: 'loc'|'flag'|'keys'|'rup'|'ping'|'die'|'system', ...}; keys entries carry the absolute count k of
// dungeon i. A poll gets the system lines after since in log (shaped like a race's, for the room screens) and the others
// after esince in events; an esince of 0 or older than the log gets state {locs, flags, keys} to start from instead.
const crypto = require('crypto');

const SEATS = 4;
const ROOM_S = 14 * 24 * 3600;      // a co-op run of 2+ players can go on for days; renewed by every stored poll
const SOLO_S = 24 * 3600;           // a running room with one player (or none) left in it
const OPEN_S = 3600;                // a room that never starts
const LOG_KEEP = 500;
const EVENTS_PER_POLL = 64;
const NOISE_PER_POLL = 20;          // ping, die and keys entries one poll may add to the log
const CAUSES = 32;                  // key sources or doors remembered per dungeon and direction
const EVENTS_OUT = 200;             // events one poll answer carries; a client behind catches up over the next polls
const MAX_ROOMS = 1000;             // live rooms on the server; create answers 503 busy past it
const SEEN_MS = 5000;               // a poll that changed nothing is stored only this often, for lastSeen
const LOCS = 1024, BLOCK = 0x500, SM_BLOCK = 0x150, KEY_DUNGEONS = 15;
const AWAY_MS = 15 * 1000;
const LISTED_MS = 2 * 60 * 1000;   // a public room nobody polled for this long leaves the list
const CODE_CHARS = 'ABCDEFGHJKLMNPQRSTUVWXYZ23456789';
const GAMES = { z3: true };   // ALttP alone for now; sm and smz3 rooms work too but are not offered
const SPRITE_LEN = 0x7000 + 120 + 4;   // Link's sheet, 4 palettes and the gloves (core/gen/smz3_sprite.c)
const SPRITE_B64 = Math.ceil(SPRITE_LEN / 3) * 4;
const SHARED = new Set(['loc', 'flag', 'mflag', 'key', 'rup']);   // the events a race-mode room ('share': 'none') refuses

module.exports = function coop(ctx) {
  const { hmac, send, readJson, onlyKeys, limited, clean } = ctx;
  const clock = ctx.now || Date.now;
  const r = require('./redis')({ host: process.env.SMZ3_REDIS_HOST || '127.0.0.1', port: Number(process.env.SMZ3_REDIS_PORT || 6379), db: Number(process.env.SMZ3_REDIS_DB || 5) });
  const K = s => 'smz3:coop:' + s;
  const VERSION = process.env.SMZ3_APP_VERSION || '';

  const locks = new Map();
  function locked(id, fn) {
    const prev = locks.get(id) || Promise.resolve();
    const next = prev.then(fn, fn);
    locks.set(id, next.catch(() => {}));
    next.finally(() => { if (locks.get(id) === next) locks.delete(id); }).catch(() => {});
    return next;
  }

  async function load(id) { const s = await r.cmd('GET', K('room:' + id)); return s ? JSON.parse(s) : null; }
  const ttlOf = room => room.state === 'open' ? OPEN_S : room.players.filter(p => !p.left).length >= 2 ? ROOM_S : SOLO_S;
  async function store(room) {
    const ttl = ttlOf(room);
    await r.cmd('SET', K('room:' + room.id), JSON.stringify(room), 'EX', String(ttl));
    await r.cmd('EXPIRE', K('code:' + room.code), String(ttl));
    await r.cmd('ZADD', K('rooms'), String(clock() + ttl * 1000), room.id);
    if (room.public && room.players.some(p => !p.left) && freeSeat(room) >= 0) await r.cmd('ZADD', K('open'), room.createdAt, room.id);
    else if (room.public) await r.cmd('ZREM', K('open'), room.id);
  }

  const tokenOf = (id, pid) => id + '.' + pid + '.' + hmac('coop:' + id + '.' + pid);
  function readToken(t) {
    const p = String(t || '').split('.');
    if (p.length !== 3) return null;
    const want = Buffer.from(hmac('coop:' + p[0] + '.' + p[1])), sig = Buffer.from(p[2]);
    return sig.length === want.length && crypto.timingSafeEqual(sig, want) ? { id: p[0], pid: p[1] } : null;
  }

  function note(room, kind, seat, fields) {
    room.seq++;
    const who = kind === 'system' ? room.players.find(p => p.seat === seat && !p.left) : null;
    room.log.push(Object.assign({ seq: room.seq, at: clock(), kind, seat }, who ? { pid: who.pid, name: who.name } : {}, fields));
    if (room.log.length > LOG_KEEP) room.log.splice(0, room.log.length - LOG_KEEP);
  }

  function freeSeat(room) {
    for (let s = 0; s < SEATS; s++) if (!room.players.some(p => p.seat === s && !p.left)) return s;
    return -1;
  }
  function newPlayer(b, seat) {
    return { pid: crypto.randomBytes(4).toString('hex'), seat, install: b.install, name: clean(b.player, 24) || 'Player',
      country: /^[A-Z]{2}$/.test(b.country) ? b.country : '', joinedAt: clock(), lastSeen: clock(), where: null, tunic: 0, label: true, sprite: '', link: '', ready: false };
  }

  function view(room) {
    const v = { code: room.code, game: room.game, format: 'coop', size: SEATS, state: room.state, creator: room.creator, options: room.options,
      players: room.players.filter(p => !p.left).map(p => ({ pid: p.pid, seat: p.seat, name: p.name, country: p.country,
        away: clock() - p.lastSeen > AWAY_MS, where: p.where, tunic: p.tunic || 0, label: p.label !== false, sprite: p.sprite || '',
        link: p.link || '', ready: p.ready === true })) };
    if (room.state === 'running') { v.seed = room.seed; v.settings = room.settings; v.startAt = room.startAt; }
    return v;
  }
  const snapshot = room => ({ locs: room.locs, flags: room.flags, mflags: room.mflags || {}, keys: room.keys.map(k => k.count) });

  // A client's events into the room; returns nothing, the changes go to the log.
  function take(room, me, events) {
    let noise = 0, rup = 0;
    for (const e of events.slice(0, EVENTS_PER_POLL)) {
      if (!e || typeof e !== 'object' || (room.options.share === 'none' && SHARED.has(e.t))) continue;
      if (e.t === 'loc' && Number.isInteger(e.l) && e.l >= 0 && e.l < LOCS) {
        if (room.locs.includes(e.l)) continue;
        room.locs.push(e.l);
        note(room, 'loc', me.seat, { l: e.l });
      } else if (e.t === 'flag' && Number.isInteger(e.o) && e.o >= 0 && e.o < BLOCK && Number.isInteger(e.m) && e.m > 0 && e.m < 256) {
        const was = room.flags[e.o] || 0, now = was | e.m;
        if (now === was) continue;
        room.flags[e.o] = now;
        note(room, 'flag', me.seat, { o: e.o, m: now & ~was });
      } else if (e.t === 'mflag' && Number.isInteger(e.o) && e.o >= 0 && e.o < SM_BLOCK && Number.isInteger(e.m) && e.m > 0 && e.m < 256) {
        room.mflags = room.mflags || {};
        const was = room.mflags[e.o] || 0, now = was | e.m;
        if (now === was) continue;
        room.mflags[e.o] = now;
        note(room, 'mflag', me.seat, { o: e.o, m: now & ~was });
      } else if (e.t === 'key' && Number.isInteger(e.i) && e.i >= 0 && e.i < KEY_DUNGEONS && (e.d === 1 || e.d === -1)) {
        const k = room.keys[e.i], cause = typeof e.c === 'string' && e.c ? e.c.slice(0, 24) : '';
        const set = e.d > 0 ? k.got : k.spent;
        if (++noise > NOISE_PER_POLL || (cause && !set.includes(cause) && set.length >= CAUSES)) continue;
        if (cause && set.includes(cause)) { note(room, 'keys', me.seat, { i: e.i, k: k.count }); continue; }   // both took it: the count stands
        if (cause) set.push(cause);
        k.count = Math.max(0, k.count + e.d);
        note(room, 'keys', me.seat, { i: e.i, k: k.count });
      } else if (e.t === 'rup' && Number.isInteger(e.d) && e.d !== 0 && Math.abs(e.d) <= 999 && room.options.rupees === 'shared') {
        rup += e.d;   // one entry a poll: clients add up the d of every rup entry
      } else if (e.t === 'die') {
        if (++noise <= NOISE_PER_POLL) note(room, 'die', me.seat, {});   // Link's death, for the others' notice; nothing in the room's state
      } else if (e.t === 'ping' && Number.isInteger(e.x) && Number.isInteger(e.y) && e.x >= 0 && e.x < 2048 && e.y >= 0 && e.y < 1024) {
        if (++noise <= NOISE_PER_POLL) note(room, 'ping', me.seat, { x: e.x, y: e.y });   // a mark on the tracker map; nothing in the room's state
      }
    }
    if (rup) note(room, 'rup', me.seat, { d: rup });
  }

  async function newCode() {
    for (let i = 0; i < 20; i++) {
      let c = '';
      for (const b of crypto.randomBytes(5)) c += CODE_CHARS[b % CODE_CHARS.length];
      if ((await r.cmd('SET', K('code:' + c), 'x', 'NX', 'EX', String(OPEN_S))) === 'OK') return c;
    }
    throw new Error('no code');
  }

  // Drops the expired rooms from the counts and lists; true when the server holds MAX_ROOMS live rooms already.
  async function roomsFull() {
    const now = String(clock()), gone = await r.cmd('ZRANGEBYSCORE', K('rooms'), '-inf', now, 'LIMIT', '0', '500');
    if (gone && gone.length) { await r.cmd('ZREM', K('open'), ...gone); await r.cmd('ZREM', K('rooms'), ...gone); }
    return (await r.cmd('ZCARD', K('rooms'))) >= MAX_ROOMS;
  }

  const fail = (res, code, error, more) => send(res, code, Object.assign({ error }, more));
  const okVersion = v => !VERSION || v === VERSION;
  const validInstall = i => /^[0-9a-f-]{16,40}$/.test(String(i)) && !/^[0-]+$/.test(String(i));
  const gameOf = v => GAMES[v] ? v : null;

  function onRoom(res, token, fn) {
    const t = readToken(token);
    if (!t) return fail(res, 400, 'invalid');
    locked(t.id, async () => {
      const room = await load(t.id);
      if (!room) return fail(res, 404, 'no such room');
      const me = room.players.find(p => p.pid === t.pid && !p.left);
      if (!me) return fail(res, 403, 'not in this room');
      const seq = room.seq, where = JSON.stringify(me.where), seen = me.lastSeen;
      me.lastSeen = clock();
      const out = await fn(room, me);
      if (!out || !out.quiet || room.seq !== seq || JSON.stringify(me.where) !== where || clock() - seen >= SEEN_MS) await store(room);
      if (out) { delete out.quiet; send(res, 200, out); }
    }).catch(e => { console.error('coop', e.message); fail(res, 503, 'co-op server unavailable'); });
  }

  // A player's Link block: POST stores it (base64 of SPRITE_LEN bytes) for the room's life, GET hands a seat's out.
  function sprite(req, res, url, ip) {
    const t = readToken(url.searchParams.get('token'));
    if (!t) return fail(res, 400, 'invalid');
    if (req.method === 'GET') {
      if (limited('cs', ip, 600)) return fail(res, 429, 'slow down');
      const seat = Number(url.searchParams.get('seat'));
      return load(t.id).then(async room => {
        if (!room || !room.players.some(q => q.pid === t.pid && !q.left)) return fail(res, 403, 'not in this room');
        const who = room.players.find(q => q.seat === seat && !q.left);
        const data = who && who.sprite ? await r.cmd('GET', K('sprite:' + t.id + ':' + who.pid)) : null;
        if (!data) return fail(res, 404, 'none');
        send(res, 200, data, 'text/plain');
      }).catch(() => fail(res, 503, 'co-op server unavailable'));
    }
    if (req.method !== 'POST') return fail(res, 405, 'method');
    if (limited('c', ip, 3600)) return fail(res, 429, 'slow down');
    const chunks = [];
    let size = 0, over = Number(req.headers['content-length']) > SPRITE_B64 + 2;
    req.on('data', c => { size += c.length; if (size > SPRITE_B64 + 2) over = true; else if (!over) chunks.push(c); });
    req.on('end', () => {
      const text = Buffer.concat(chunks).toString('latin1').trim();
      const raw = /^[A-Za-z0-9+/]*={0,2}$/.test(text) ? Buffer.from(text, 'base64') : Buffer.alloc(0);
      if (over || raw.length !== SPRITE_LEN) return fail(res, 400, 'invalid');
      locked(t.id, async () => {
        const room = await load(t.id);
        if (!room) return fail(res, 404, 'no such room');
        const me = room.players.find(q => q.pid === t.pid && !q.left);
        if (!me) return fail(res, 403, 'not in this room');
        await r.cmd('SET', K('sprite:' + t.id + ':' + me.pid), raw.toString('base64'), 'EX', String(ROOM_S));
        me.sprite = crypto.createHash('sha1').update(raw).digest('hex').slice(0, 16);
        await store(room);
        send(res, 200, { sprite: me.sprite });
      }).catch(() => fail(res, 503, 'co-op server unavailable'));
    });
  }

  return function routes(req, res, url, ip) {
    const p = url.pathname;
    if (req.method === 'GET' && p === '/api/coop/open') {
      const game = gameOf(url.searchParams.get('game'));
      if (!game) { fail(res, 400, 'unknown game'); return true; }
      if (limited('co', ip, 3 * 3600)) { fail(res, 429, 'slow down'); return true; }
      r.cmd('ZREMRANGEBYSCORE', K('open'), '-inf', String(clock() - ROOM_S * 1000)).then(() => r.cmd('ZREVRANGE', K('open'), '0', '49')).then(async ids => {
        const rooms = [];
        for (const id of ids || []) {
          const room = await load(id);
          if (!room) { await r.cmd('ZREM', K('open'), id); continue; }
          const here = room.players.filter(q => !q.left);
          if (room.game !== game || here.length >= SEATS || !here.some(q => clock() - q.lastSeen <= LISTED_MS)) continue;
          const creator = here.find(q => q.pid === room.creator) || here[0];
          rooms.push({ code: room.code, format: 'coop', size: SEATS, players: here.length, creator: creator ? creator.name : 'Player' });
        }
        send(res, 200, { rooms });
      }).catch(() => fail(res, 503, 'co-op server unavailable'));
      return true;
    }
    if (p === '/api/coop/sprite') { sprite(req, res, url, ip); return true; }
    if (req.method !== 'POST' || !p.startsWith('/api/coop/') || p === '/api/coop/ws') return false;
    const what = p.slice('/api/coop/'.length);
    if (what === 'poll' ? limited('cp', ip, 4 * 3600) : limited('c', ip, 3600)) { fail(res, 429, 'slow down'); return true; }
    readJson(req, res, b => {
      if (what === 'create') {
        const game = gameOf(b.game);
        if (!onlyKeys(b, ['install', 'player', 'country', 'version', 'game', 'public', 'share']) || !validInstall(b.install) || !game) return fail(res, 400, 'invalid');
        if (!okVersion(b.version)) return fail(res, 409, 'version', { need: VERSION });
        if (limited('cc', ip, 30)) return fail(res, 429, 'slow down');
        return roomsFull().then(full => full ? fail(res, 503, 'busy') : newCode().then(code => {
          const id = crypto.randomBytes(8).toString('hex'), me = newPlayer(b, 0);
          const room = { id, code, game, public: b.public === true, version: String(b.version || ''), creator: me.pid, state: 'open', createdAt: clock(),
            options: { rupees: 'shared', ammo: 'own', share: b.share === 'none' ? 'none' : 'all' }, players: [me], seq: 0, log: [], locs: [], flags: {}, mflags: {},
            keys: Array.from({ length: KEY_DUNGEONS }, () => ({ count: 0, got: [], spent: [] })) };
          note(room, 'system', 0, { text: me.name + ' made the room' });
          return r.cmd('SET', K('code:' + code), id, 'EX', String(OPEN_S)).then(() => store(room))
            .then(() => send(res, 200, { token: tokenOf(id, me.pid), id, code }));
        })).catch(() => fail(res, 503, 'co-op server unavailable'));
      }
      if (what === 'join') {
        const game = gameOf(b.game);
        if (!onlyKeys(b, ['install', 'player', 'country', 'version', 'code', 'game']) || !validInstall(b.install) || !game) return fail(res, 400, 'invalid');
        const code = String(b.code || '').toUpperCase().replace(/[^A-Z0-9]/g, '');
        return r.cmd('GET', K('code:' + code)).then(id => {
          if (!id || id === 'x') return fail(res, 404, 'no such room');
          return locked(id, async () => {
            const room = await load(id);
            if (!room) return fail(res, 404, 'no such room');
            if (room.version !== String(b.version || '') || !okVersion(b.version)) return fail(res, 409, 'version', { need: room.version });
            if (room.game !== game) return fail(res, 409, 'other game', { game: room.game });
            const again = room.players.find(q => q.install === b.install && !q.left);
            if (again) return send(res, 200, { token: tokenOf(id, again.pid), id, code: room.code });   // the same device back in, at any time
            const seat = freeSeat(room);
            if (seat < 0) return fail(res, 409, 'full');
            const me = newPlayer(b, seat);
            const gone = room.players.filter(q => q.left);
            if (gone.length >= SEATS) room.players.splice(room.players.indexOf(gone[0]), 1);   // join and leave cannot grow the room
            room.players.push(me);
            note(room, 'system', seat, { text: me.name + ' joined' });
            await store(room);
            send(res, 200, { token: tokenOf(id, me.pid), id, code: room.code });
          });
        }).catch(() => fail(res, 503, 'co-op server unavailable'));
      }
      if (!onlyKeys(b, ['token', 'since', 'esince', 'events', 'where', 'me', 'rupees', 'ammo', 'share', 'link', 'tunic', 'ready'])) return fail(res, 400, 'invalid');
      onRoom(res, b.token, async (room, me) => {
        const now = clock();
        switch (what) {
        case 'start':
          if (me.pid !== room.creator || room.state !== 'open') return fail(res, 409, 'not now');
          if (b.rupees === 'own' || b.rupees === 'shared') room.options.rupees = b.rupees;
          if (b.ammo === 'own' || b.ammo === 'shared') room.options.ammo = b.ammo;
          if (b.share === 'all' || b.share === 'none') room.options.share = b.share;
          room.seed = String(crypto.randomInt(100000000, 1000000000));
          room.settings = JSON.stringify({ game: room.game, seed: room.seed, z3: {}, coop: true });
          room.state = 'running';
          room.startAt = now;
          for (const q of room.players) q.ready = true;   // the creator may start before everyone is ready: they play as they are
          note(room, 'system', me.seat, { text: 'The run starts' });
          return { room: view(room), seat: me.seat };
        case 'look':
          if (room.state !== 'open' && room.state !== 'running') return fail(res, 409, 'not now');
          if (typeof b.link === 'string') me.link = clean(b.link, 31);
          if (Number.isInteger(b.tunic) && (b.tunic === 0 || (b.tunic >= 0x8000 && b.tunic <= 0xFFFF))) me.tunic = b.tunic;
          if (typeof b.ready === 'boolean' && (room.state === 'open' || !me.ready)) me.ready = b.ready;   // a running run is not left by unreadying
          return { room: view(room), seat: me.seat };
        case 'leave':
          me.left = true;
          note(room, 'system', me.seat, { text: me.name + ' left' });
          if (me.pid === room.creator) { const next = room.players.find(q => !q.left); if (next) room.creator = next.pid; }
          return { room: view(room) };
        case 'poll': {
          if (b.where && typeof b.where === 'object') {
            const w = b.where, n = v => Number.isInteger(v) ? v : 0;
            me.where = { g: n(w.g), w: n(w.w), a: n(w.a), x: n(w.x), y: n(w.y) };
          }
          if (b.me && typeof b.me === 'object') {
            if (Number.isInteger(b.me.tunic) && (b.me.tunic === 0 || (b.me.tunic >= 0x8000 && b.me.tunic <= 0xFFFF))) me.tunic = b.me.tunic;
            if (typeof b.me.label === 'boolean') me.label = b.me.label;
          }
          if (Array.isArray(b.events) && room.state === 'running') take(room, me, b.events);
          const since = Number.isInteger(b.since) ? b.since : 0, esince = Number.isInteger(b.esince) ? b.esince : 0;
          const out = { now, room: view(room), you: me.pid, seat: me.seat, seq: room.seq, quiet: true };
          out.log = room.log.filter(e => e.seq > since && e.kind === 'system');
          const oldest = room.log.length ? room.log[0].seq : room.seq + 1;
          // new (a seat taken again: the log's events of that seat were the one who left) or too far behind: the whole state
          if ((esince === 0 || esince < oldest - 1) && room.state === 'running') out.state = snapshot(room);
          else {
            out.events = [];
            for (const e of room.log) if (e.seq > esince && e.kind !== 'system' && out.events.push(e) >= EVENTS_OUT) break;
            if (out.events.length >= EVENTS_OUT) out.seq = out.events[EVENTS_OUT - 1].seq;   // the client's next esince
          }
          return out;
        }
        default: return fail(res, 404, 'not found');
        }
      });
    });
    return true;
  };
};
