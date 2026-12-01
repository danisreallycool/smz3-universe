// One player on every device, and what the RomM sync needs from the server (docs/PLAN_ROMM_SYNC.md, step 2).
//   POST /api/player/code {install}                 -> {code, expiresAt}   a short code another device enters to join
//   POST /api/player/link {install, code}           -> {ok, player}        this install joins the code's player
//   GET  /api/player?install=                       -> {player, devices}
//   POST /api/player/recovery {install, renew?, current?} -> {code}   the player's recovery code, made on first ask; renew replaces
//        it, which takes the first device or the current code
//   POST /api/player/recover {install, code}        -> {ok, player}   this install joins the code's player (every device lost)
//   POST /api/player/unlink {install, device?, code?} -> {ok, player}  device (this install if none) leaves its player; removing
//        another device takes the first device or the recovery code
//   POST /api/sync/hash {install, run, hash, online?, playMs?, proof?} -> {ok}   a save or state SMZ3 itself wrote
//   GET  /api/sync/hash?install=&run=&hash=         -> {known, playMs?, proof?}
//   POST /api/sync/hold {install, run, force?}      -> {ok} or 409 {holder}   an online run plays on one device at a time
//   POST /api/sync/release {install, run}           -> {ok}
// A player's id is the install id of its first device, so data keyed by install before linking stays valid. Every other
// route sees the player id in place of the install (server.js maps it), which makes ladders, daily attempts, goals, gems
// and race rejoins follow the player across devices.
const fs = require('fs');
const path = require('path');
const crypto = require('crypto');
const { net } = require('./limits');

const CODE_MS = 10 * 60 * 1000;
// Wrong link (or recovery) codes the whole server takes in a clock hour; past it every redemption gets 429 until the hour ends.
const FAILS_PER_HOUR = 200;
const FAILS_PER_NET = 20;   // one address block trips this first, so the global cap stays a last resort
const HASH_KEEP_MS = 90 * 24 * 3600 * 1000;
const PROOFS_MAX = 3000;   // hashes carrying a proof across all players (12 KB each, all rewritten on a save); past it the oldest go
const HASHES_MAX = 200000;   // all hashes; past it the oldest go
const HASHES_PER_RUN = 64;
const RUNS_PER_PLAYER = 32;
const HOLD_MS = 7 * 24 * 3600 * 1000;
const PROOF_MAX = 12000;   // what /api/finish takes; a longer one is not kept
const SAVE_MS = 5000;
const RUN_RE = /^(?!(?:__proto__|constructor|prototype)$)[A-Za-z0-9_-]{1,64}$/;
const HASH_RE = /^[0-9a-f]{16,128}$/;
// Recovery codes: 20 Crockford base32 characters (100 bits), shown as 4 groups of 5. They hold no personal data and work
// like the install ids, which already are the players' only credential.
const B32 = '0123456789ABCDEFGHJKMNPQRSTVWXYZ';
const newRecovery = () => Array.from({ length: 20 }, (_, i) => (i && i % 5 === 0 ? '-' : '') + B32[crypto.randomInt(32)]).join('');
const readRecovery = c => {
  const t = String(c || '').toUpperCase().replace(/[\s-]/g, '').replace(/O/g, '0').replace(/[IL]/g, '1');
  return /^[0-9A-HJKMNP-TV-Z]{20}$/.test(t) ? t.replace(/(.{5})(?=.)/g, '$1-') : null;
};
const sameCode = (a, b) => a.length === b.length && crypto.timingSafeEqual(Buffer.from(a), Buffer.from(b));
// The holder as other devices see it: install ids are credentials, so never another device's own.
const tag = install => crypto.createHash('sha256').update(install).digest('hex').slice(0, 12);
const own = (o, k) => (Object.hasOwn(o, k) ? o[k] : undefined);

module.exports = function players(ctx) {
  const { DIR, send, readJson, onlyKeys, limited, validInstall } = ctx;
  const clock = ctx.now || Date.now;
  const FILE = path.join(DIR, 'players.json');
  // of[install] = player; codes[code] = {player, exp}; hashes[player][run][hash] = {at, playMs?, proof?}
  // holds[player][run] = {install, at}; recovery[player] = code; recovered[code] = player
  let db = { of: {}, codes: {}, hashes: {}, holds: {}, recovery: {}, recovered: {} };
  try { db = Object.assign(db, JSON.parse(fs.readFileSync(FILE, 'utf8'))); } catch (e) {}
  let dirty = false;
  const save = () => { dirty = true; };
  function flush() {
    if (!dirty) return;
    try {
      fs.writeFileSync(FILE + '.tmp', JSON.stringify(db));
      fs.renameSync(FILE + '.tmp', FILE);
      dirty = false;
    } catch (e) { console.log('players.json not saved:', e.message); }
  }
  function prune(now) {
    for (const [c, v] of Object.entries(db.codes)) if (v.exp < now) { delete db.codes[c]; dirty = true; }
    for (const [player, holds] of Object.entries(db.holds)) {
      for (const [run, h] of Object.entries(holds)) if (now - h.at > HOLD_MS) { delete holds[run]; dirty = true; }
      if (!Object.keys(holds).length) { delete db.holds[player]; dirty = true; }
    }
  }
  function pruneHashes(now) {
    const proofs = [];
    for (const [player, runs] of Object.entries(db.hashes)) {
      for (const [run, byHash] of Object.entries(runs)) {
        for (const [hash, h] of Object.entries(byHash)) {
          if (!(now - h.at <= HASH_KEEP_MS)) { delete byHash[hash]; dirty = true; } else if (h.proof) proofs.push([h.at, byHash, hash]);
        }
        if (!Object.keys(byHash).length) { delete runs[run]; dirty = true; }
      }
      if (!Object.keys(runs).length) { delete db.hashes[player]; dirty = true; }
    }
    if (proofs.length > PROOFS_MAX) {
      proofs.sort((a, b) => a[0] - b[0]).slice(0, proofs.length - PROOFS_MAX).forEach(([, byHash, hash]) => delete byHash[hash]);
      dirty = true;
    }
    const all = [];
    for (const runs of Object.values(db.hashes)) for (const byHash of Object.values(runs)) for (const [hash, h] of Object.entries(byHash)) all.push([h.at, byHash, hash]);
    if (all.length > HASHES_MAX) {
      all.sort((a, b) => a[0] - b[0]).slice(0, all.length - HASHES_MAX).forEach(([, byHash, hash]) => delete byHash[hash]);
      dirty = true;
    }
    added = 0;
  }
  let added = 0;   // hashes stored since the last prune: a burst prunes at once instead of waiting the hour
  pruneHashes(clock());
  setInterval(() => { prune(clock()); flush(); }, SAVE_MS).unref();
  setInterval(() => pruneHashes(clock()), 3600000).unref();
  process.on('exit', flush);
  for (const sig of ['SIGTERM', 'SIGINT']) process.once(sig, () => process.exit(0));   // exit runs every module's flush

  const of = install => (typeof install === 'string' && Object.hasOwn(db.of, install) ? db.of[install] : install);
  // An install other devices joined, and that has not left them: linking it elsewhere would strand them.
  const leads = install => !Object.hasOwn(db.of, install) && Object.values(db.of).includes(install);
  const devicesOf = player => (Object.hasOwn(db.of, player) ? 0 : 1) + Object.values(db.of).filter(x => x === player).length;

  const fails = { link: { hour: 0, n: 0 }, recover: { hour: 0, n: 0 } };
  const failsBy = { hour: 0, n: new Map() };   // wrong codes per address block (link and recovery together), this clock hour
  function capped(kind, now, ip) {
    const f = fails[kind], hour = Math.floor(now / 3600000);
    if (f.hour !== hour) { f.hour = hour; f.n = 0; }
    if (failsBy.hour !== hour) { failsBy.hour = hour; failsBy.n.clear(); }
    const mine = failsBy.n.get(net(ip)) || 0;
    return mine >= FAILS_PER_NET || (mine > 0 && f.n >= FAILS_PER_HOUR);   // the global cap never locks out a net with no wrong codes
  }
  function wrong(kind, ip) {
    fails[kind].n++;
    const k = net(ip);
    failsBy.n.set(k, (failsBy.n.get(k) || 0) + 1);
  }
  function liveCode(code, now) {
    let found = null;
    for (const [c, v] of Object.entries(db.codes)) if (sameCode(c, code) && v.exp >= now) found = [c, v];
    return found;
  }
  // Every install in player goes to player; the player's own first install, when it leaves, starts a new player of its own.
  function join(install, player) {
    if (player === install) delete db.of[install]; else db.of[install] = player;
    save();
  }

  function routes(req, res, url, ip) {
    const p = url.pathname, now = clock();
    if (req.method === 'GET' && p === '/api/player') {
      const install = url.searchParams.get('install');
      if (!validInstall(install)) { send(res, 400, { error: 'bad install' }); return true; }
      const player = of(install);
      send(res, 200, { player, devices: devicesOf(player) });
      return true;
    }
    if (req.method === 'POST' && p === '/api/player/code') {
      if (limited('code', ip, 10)) { send(res, 429, { error: 'slow down' }); return true; }
      readJson(req, res, b => {
        if (!onlyKeys(b, ['install']) || !validInstall(b.install)) return send(res, 400, { error: 'bad request' });
        let code;
        do code = String(crypto.randomInt(0, 1e6)).padStart(6, '0'); while (Object.hasOwn(db.codes, code));
        db.codes[code] = { player: of(b.install), exp: now + CODE_MS };
        save();
        send(res, 200, { code, expiresAt: now + CODE_MS });
      });
      return true;
    }
    if (req.method === 'POST' && p === '/api/player/link') {
      if (limited('link', ip, 10) || capped('link', now, ip)) { send(res, 429, { error: 'slow down' }); return true; }
      readJson(req, res, b => {
        if (!onlyKeys(b, ['install', 'code']) || !validInstall(b.install) || !/^\d{6}$/.test(String(b.code || ''))) return send(res, 400, { error: 'bad request' });
        const found = liveCode(String(b.code), now);
        if (!found) { wrong('link', ip); return send(res, 404, { error: 'unknown or expired code' }); }
        const [code, c] = found;
        if (leads(b.install)) return send(res, 409, { error: 'this device already has other devices linked to it' });
        delete db.codes[code];
        join(b.install, c.player);
        send(res, 200, { ok: true, player: c.player });
      });
      return true;
    }
    if (req.method === 'POST' && p === '/api/player/recovery') {
      if (limited('recovery', ip, 20)) { send(res, 429, { error: 'slow down' }); return true; }
      readJson(req, res, b => {
        if (!onlyKeys(b, ['install', 'renew', 'current']) || !validInstall(b.install)) return send(res, 400, { error: 'bad request' });
        const player = of(b.install);
        let code = own(db.recovery, player);
        if (code && b.renew && b.install !== player) {
          const current = readRecovery(b.current);
          if (!current || !sameCode(current, code)) return send(res, 403, { error: 'a new recovery code takes the current one, or the first device' });
        }
        if (!code || b.renew) {
          if (code) delete db.recovered[code];
          do code = newRecovery(); while (Object.hasOwn(db.recovered, code));
          db.recovery[player] = code;
          db.recovered[code] = player;
          save();
        }
        send(res, 200, { code });
      });
      return true;
    }
    if (req.method === 'POST' && p === '/api/player/recover') {
      if (limited('recover', ip, 10) || capped('recover', now, ip)) { send(res, 429, { error: 'slow down' }); return true; }
      readJson(req, res, b => {
        if (!onlyKeys(b, ['install', 'code']) || !validInstall(b.install)) return send(res, 400, { error: 'bad request' });
        const code = readRecovery(b.code), player = code && own(db.recovered, code);
        if (!code) return send(res, 400, { error: 'a recovery code has 20 letters and digits' });
        if (!player) { wrong('recover', ip); return send(res, 404, { error: 'unknown recovery code' }); }
        if (of(b.install) === player) return send(res, 200, { ok: true, player });
        if (leads(b.install)) return send(res, 409, { error: 'this device already has other devices linked to it' });
        join(b.install, player);
        send(res, 200, { ok: true, player });
      });
      return true;
    }
    if (req.method === 'POST' && p === '/api/player/unlink') {
      if (limited('unlink', ip, 20)) { send(res, 429, { error: 'slow down' }); return true; }
      readJson(req, res, b => {
        if (!onlyKeys(b, ['install', 'device', 'code']) || !validInstall(b.install) || (b.device !== undefined && !validInstall(b.device))) return send(res, 400, { error: 'bad request' });
        const player = of(b.install), device = b.device === undefined ? b.install : b.device;
        if (of(device) !== player) return send(res, 404, { error: 'that device is not one of this player\'s' });
        if (device !== b.install && b.install !== player) {
          if (capped('recover', now, ip)) return send(res, 429, { error: 'slow down' });
          const want = own(db.recovery, player), got = readRecovery(b.code);
          if (!want || !got || !sameCode(got, want)) { wrong('recover', ip); return send(res, 403, { error: 'removing another device takes the recovery code' }); }
        }
        if (device !== player) join(device, device);
        else if (devicesOf(player) > 1) { db.of[device] = crypto.randomUUID(); save(); }   // the others keep the player and its data
        send(res, 200, { ok: true, player: of(b.install) });
      });
      return true;
    }
    if (req.method === 'GET' && p === '/api/sync/hash') {
      const install = url.searchParams.get('install'), run = url.searchParams.get('run'), hash = url.searchParams.get('hash');
      if (!validInstall(install) || !RUN_RE.test(run || '') || !HASH_RE.test(hash || '')) { send(res, 400, { error: 'bad request' }); return true; }
      const h = own(own(own(db.hashes, of(install)) || {}, run) || {}, hash);
      send(res, 200, h ? { known: true, playMs: h.playMs, proof: h.proof } : { known: false });
      return true;
    }
    if (req.method === 'POST' && p === '/api/sync/hash') {
      if (limited('hash', ip, 120)) { send(res, 429, { error: 'slow down' }); return true; }
      readJson(req, res, b => {
        if (!onlyKeys(b, ['install', 'run', 'hash', 'online', 'playMs', 'proof']) || !validInstall(b.install) || !RUN_RE.test(String(b.run || '')) ||
            !HASH_RE.test(String(b.hash || '')) || (b.playMs !== undefined && !(Number.isInteger(b.playMs) && b.playMs >= 0)) ||
            (b.proof !== undefined && (typeof b.proof !== 'string' || b.proof.length > 16384))) return send(res, 400, { error: 'bad request' });
        const player = of(b.install), hold = own(own(db.holds, player) || {}, b.run);
        if (b.online && hold && hold.install !== b.install) return send(res, 409, { error: 'another device holds this run', holder: tag(hold.install) });
        const runs = (db.hashes[player] = own(db.hashes, player) || {}), byHash = (runs[b.run] = own(runs, b.run) || {});
        const proof = b.online && b.proof && b.proof.length <= PROOF_MAX ? b.proof : undefined;
        if (proof) for (const h of Object.values(byHash)) delete h.proof;   // only the newest proof of a run is kept
        byHash[b.hash] = Object.assign({ at: now }, b.online ? { playMs: b.playMs, proof } : {});
        if (++added > 500) pruneHashes(now);
        const keys = Object.keys(byHash);
        if (keys.length > HASHES_PER_RUN) keys.sort((x, y) => byHash[x].at - byHash[y].at).slice(0, keys.length - HASHES_PER_RUN).forEach(k => delete byHash[k]);
        const lastAt = r => Math.max(0, ...Object.values(runs[r]).map(h => h.at));
        const ids = Object.keys(runs);
        if (ids.length > RUNS_PER_PLAYER) ids.sort((x, y) => lastAt(x) - lastAt(y)).slice(0, ids.length - RUNS_PER_PLAYER).forEach(r => delete runs[r]);
        save();
        send(res, 200, { ok: true });
      });
      return true;
    }
    if (req.method === 'POST' && (p === '/api/sync/hold' || p === '/api/sync/release')) {
      if (limited('hold', ip, 120)) { send(res, 429, { error: 'slow down' }); return true; }
      readJson(req, res, b => {
        if (!onlyKeys(b, ['install', 'run', 'force']) || !validInstall(b.install) || !RUN_RE.test(String(b.run || ''))) return send(res, 400, { error: 'bad request' });
        const player = of(b.install), holds = (db.holds[player] = own(db.holds, player) || {}), h = own(holds, b.run);
        if (p === '/api/sync/release') { if (h && h.install === b.install) delete holds[b.run]; }
        else if (h && h.install !== b.install && !b.force) return send(res, 409, { error: 'another device holds this run', holder: tag(h.install), at: h.at });
        else {
          holds[b.run] = { install: b.install, at: now };   // force: the old holder's next upload of this run is refused
          const ids = Object.keys(holds);
          if (ids.length > RUNS_PER_PLAYER) ids.sort((x, y) => holds[x].at - holds[y].at).slice(0, ids.length - RUNS_PER_PLAYER).forEach(r => delete holds[r]);
        }
        save();
        send(res, 200, { ok: true });
      });
      return true;
    }
    return false;
  }
  routes.of = of;
  return routes;
};
