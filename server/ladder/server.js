// SMZ3 online ladder: a tiny HTTP service with no dependencies.
//   POST /api/start   {install, kind, game?, preset?} -> {token, seed?}   (kind: original | monthly | weekly; preset: original only)
//   Tokens: id.install.kind.period.startedAt.sig for smz3, id.install.kind.period.startedAt.game.sig for the other games,
//   id.install.kind.period.startedAt.game.preset.sig for a race preset's table (PRESETS).
//   POST /api/finish  {token, timeMs, player, country, proof, seed?} -> {ok, rank}   (proof: "loc ms" lines, see below)
//   GET  /api/ladder  ?kind=original[&preset=] | ?kind=monthly&month=YYYY-MM | ?kind=weekly&week=YYYY-Www
//   GET  /api/monthly ?game=                       -> {month, seed, months:[...], playing}
//   GET  /api/weekly  ?game=                       -> {week, seed, weeks:[...], endsAt, playing}
//   POST /api/playing {token}                      -> {ok, playing?}   a ranked monthly/weekly run is being played (playing: how many now)
//   Every ladder call takes an optional game (GAMES); without one it is smz3, so released apps keep working.
//   /api/daily..., /api/tokens: the daily timed challenge, see daily.js
//   /api/goals...: the world goals of the month, see goals.js
//   /api/race/...: online races, see race.js
//   /api/coop/...: online co-op rooms, see coop.js (its fast channel /api/coop/ws: coopws.js)
//   /api/player..., /api/sync/...: one player on every device and the RomM sync's hashes and holds, see players.js
//   GET  /api/version                              -> {tag, base}   the newest GitHub release; its files are at base + name
//   GET  /api/stats                                -> {online, weekPlayers}   for the landing page (stats.js)
//   GET  /api/games                                -> {games:[...], presets:{game:[{key, name}]}}   the games with ladders
//   GET  /api/maprando/seed ?settings=&seed=      -> a Map Rando seed as a BPS patch (maprando.js)
//   GET  /download                                 -> 302 to the latest GitHub release page
// A finished run is only accepted with a token the server signed when the run began, and its time
// cannot be longer than the wall clock time since then or shorter than its game's MIN_MS. It must also carry a proof of run, the
// checks it cleared with their play times; smz3check replays them against the known seed. A proof that cannot have
// happened is refused, one that leans on far too many checks out of logic, or is far faster than its table (speedHold), is
// held (hold) until admin.js approves it. The client only hears "not accepted" or held; the reason goes to the log.
const http = require('http');
const https = require('https');
const fs = require('fs');
const path = require('path');
const crypto = require('crypto');

const PORT = Number(process.env.PORT || 3360);
const HOST = process.env.HOST || '127.0.0.1';   // production sits behind its proxy; the staging copy listens on its own
// Staging only: the address prefixes it answers (the home network, the VPN); anything else is hung up on. Unset in production.
const ALLOW = (process.env.SMZ3_ALLOW || '').split(',').map(s => s.trim()).filter(Boolean);
// Staging only: the release tag /api/version names, to see the apps offer an update that does not exist.
const FAKE_TAG = process.env.SMZ3_FAKE_TAG || '';
const DIR = process.env.LADDER_DIR || path.join(__dirname, 'data');
const DATA = path.join(DIR, 'ladder.json');
const SECRET_FILE = path.join(DIR, 'secret');
// The shortest ladder time per game, kind and preset, well under the fastest real runs: SMZ3 runs take two hours or more (its
// weekly is 2 crystals and 1 boss), A Link to the Past's about one and a half (its weekly is Fast Ganon with 2 crystals), Super
// Metroid's about one (the weekly is a full run too, Mother Brain being its only goal). A preset has its own floor.
const MIN = 60 * 1000;
const MIN_MS = { smz3: { original: 60 * MIN, monthly: 60 * MIN, weekly: 30 * MIN },
  sm: { original: 25 * MIN, monthly: 25 * MIN, weekly: 25 * MIN, mr_s5: 35 * MIN, mr_beginner: 35 * MIN },
  z3: { original: 50 * MIN, monthly: 50 * MIN, weekly: 15 * MIN, casual_boots: 40 * MIN, standard: 45 * MIN, ad_keys: 70 * MIN } };
const minMs = (game, kind, preset) => (MIN_MS[game] || MIN_MS.smz3)[preset || kind] || MIN_MS.smz3.original;
const MAX_MS = 3 * 24 * 3600 * 1000;      // a token is good for this long after it was issued
const MAX_BODY = 16384;
const limits = require('./limits');
const CHECKER = process.env.SMZ3CHECK || path.join(__dirname, 'smz3check');
const START_PER_HOUR = 20;
const FINISH_PER_HOUR = 20;

fs.mkdirSync(DIR, { recursive: true });
if (!fs.existsSync(SECRET_FILE)) fs.writeFileSync(SECRET_FILE, crypto.randomBytes(32).toString('hex'), { mode: 0o600 });
const SECRET = fs.readFileSync(SECRET_FILE, 'utf8').trim();

// runs: {game?, kind, preset?, month?, player, timeMs, finishedAt, install} (no game: smz3, no preset: Original); used: finished token ids
let db = { runs: [], used: [] };
try { db = JSON.parse(fs.readFileSync(DATA, 'utf8')); } catch (e) {}
const used = new Set(db.used);
const inflight = new Set();   // token ids whose proof is being checked right now
// Written every few seconds when something changed, and on the way out (goals.js runs process.exit on SIGTERM/SIGINT).
let dirty = false;
function save() { dirty = true; boards.clear(); }
function flush() {
  if (!dirty) return;
  try {
    db.used = [...used].slice(-5000);
    fs.writeFileSync(DATA + '.tmp', JSON.stringify(db));
    fs.renameSync(DATA + '.tmp', DATA);
    dirty = false;
  } catch (e) { console.log('ladder.json not saved:', e.message); }
}
setInterval(flush, 5000).unref();
process.on('exit', flush);
for (const sig of ['SIGTERM', 'SIGINT']) process.once(sig, () => process.exit(0));
// GET /api/ladder, /api/monthly and /api/weekly answers for BOARD_MS, by query; an accepted finish empties it.
const BOARD_MS = 30000;
const boards = new Map();
function board(key, make) {
  const now = Date.now(), hit = boards.get(key);
  if (hit && now - hit.at < BOARD_MS) return hit.body;
  if (boards.size >= 1000) boards.clear();
  const body = make();
  boards.set(key, { at: now, body });
  return body;
}

const hmac = s => crypto.createHmac('sha256', SECRET).update(s).digest('hex');
// Each kind of token is signed under its own prefix (ladder:, daily:; race.js's are race:). Tokens issued before the prefixes
// (none) are still taken for LEGACY_MS after the first start that had them, the time PREFIX_FILE keeps.
const PREFIX_FILE = path.join(DIR, 'token-prefix-since');
if (!fs.existsSync(PREFIX_FILE)) fs.writeFileSync(PREFIX_FILE, String(Date.now()));
const PREFIX_SINCE = Number(fs.readFileSync(PREFIX_FILE, 'utf8')) || Date.now();
const LEGACY_MS = MAX_MS;   // a ladder token handed out before the change can still finish its run
const sign = (kind, body) => hmac(kind + ':' + body);
function signedBy(kind, body, sig, startedAt) {
  const same = want => { const a = Buffer.from(String(sig)), b = Buffer.from(want); return a.length === b.length && crypto.timingSafeEqual(a, b); };
  if (same(sign(kind, body))) return true;
  return Date.now() < PREFIX_SINCE + LEGACY_MS && Number(startedAt) < PREFIX_SINCE && same(hmac(body));
}
// Seeds are public, so a forged proof can look clean: a finish under half its table's median (once the table has
// HOLD_MIN_TABLE entries) is held until admin.js approves it. times: the table's other entries.
const HOLD_MIN_TABLE = 5;
function speedHold(times, timeMs) {
  if (times.length < HOLD_MIN_TABLE) return null;
  const sorted = times.slice().sort((a, b) => a - b);
  return timeMs * 2 < sorted[sorted.length >> 1] ? 'under half the median' : null;
}
const monthOf = t => new Date(t).toISOString().slice(0, 7);
// ISO week of a time, e.g. 2026-W44 (weeks start on Monday, UTC)
function weekOf(t) {
  const d = new Date(t); d.setUTCHours(0, 0, 0, 0);
  d.setUTCDate(d.getUTCDate() + 4 - (d.getUTCDay() || 7));
  const week = Math.ceil(((d - Date.UTC(d.getUTCFullYear(), 0, 1)) / 86400000 + 1) / 7);
  return d.getUTCFullYear() + '-W' + String(week).padStart(2, '0');
}
function weekEnd(t) {
  const d = new Date(t); d.setUTCHours(0, 0, 0, 0);
  return d.setUTCDate(d.getUTCDate() + 8 - (d.getUTCDay() || 7));
}
const periodNow = (kind, t) => kind === 'weekly' ? weekOf(t) : monthOf(t);
const seedOf = month => String(parseInt(hmac('seed:' + month).slice(0, 8), 16) % 900000000 + 100000000);
// The games whose finishes the checker can verify.
const GAMES = ['smz3', 'sm', 'z3'];
const gameOf = v => v === undefined || v === null || v === '' ? 'smz3' : GAMES.includes(v) ? v : null;
const gameOfRun = r => r.game || 'smz3';
const seedFor = (game, period) => game === 'smz3' ? seedOf(period) : String(parseInt(hmac('seed:' + game + ':' + period).slice(0, 8), 16) % 900000000 + 100000000);
const clean = (v, n) => String(v == null ? '' : v).replace(/[^\p{L}\p{N} _.'!-]/gu, '').trim().slice(0, n);

function onlyKeys(b, keys) {
  return b && typeof b === 'object' && !Array.isArray(b) && Object.keys(b).every(k => keys.includes(k));
}

// Who a limit counts: an IPv4 address, or an IPv6 /64 (one home or one host gets a whole /64 to pick from).
const clientKey = limits.net;

const hits = new Map();
function counted(key, max, now) {
  const list = (hits.get(key) || []).filter(t => now - t < 3600000);
  list.push(now);
  if (list.length > max + 1) list.splice(0, list.length - max - 1);   // enough to tell it is over, however hard it is hit
  hits.set(key, list);
  return list.length > max;
}
// Per /64, and per IPv6 /48 at ten times that: a /48 holds 65536 /64s, so one tunnel cannot multiply a budget past ten.
function limited(bucket, ip, max) {
  const now = Date.now(), w = limits.wide(ip);
  const over = counted(bucket + '|' + clientKey(ip), max, now);
  return (w ? counted(bucket + '|' + w, max * 10, now) : false) || over;
}

setInterval(() => {
  const now = Date.now();
  for (const [k, list] of hits) if (!list.length || now - list[list.length - 1] >= 3600000) hits.delete(k);
}, 60000).unref();

const periodOfRun = r => r.period || r.month;

// Who is playing a ranked monthly or weekly run now: each device posts its run's token while it plays (/api/playing);
// one heard from in the last LIVE_MS that has not finished counts. Kept in memory: a restart only empties it for a while.
const LIVE_MS = 10 * 60 * 1000;
const live = new Map();   // game:kind:period -> Map(install -> last heard)
function tokenParts(token) {
  const parts = String(token || '').split('.');
  if (parts.length < 6 || parts.length > 8) return null;
  return signedBy('ladder', parts.slice(0, -1).join('.'), parts[parts.length - 1], parts[4]) ? parts : null;
}
function playingNow(game, kind, period) {
  const m = live.get(game + ':' + kind + ':' + period), now = Date.now();
  if (!m) return 0;
  for (const [inst, at] of m) if (now - at > LIVE_MS) m.delete(inst);
  return m.size;
}
function ladder(game, kind, month, preset = '') {
  const best = new Map();   // best run per install
  for (const r of db.runs) {
    if (r.hold || gameOfRun(r) !== game || r.kind !== kind || (r.preset || '') !== preset || (kind !== 'original' && periodOfRun(r) !== month)) continue;
    if (!best.has(r.install) || r.timeMs < best.get(r.install).timeMs) best.set(r.install, r);
  }
  return [...best.values()].sort((a, b) => a.timeMs - b.timeMs).slice(0, 100)
    .map(({ install, ...r }) => r);
}

// Super Metroid's Original rules (docs/STANDALONE.md): Tournament logic, Split placement, and Race (no spoiler), which every
// online SM run sets. The monthly and weekly use them too; the weekly's only goal is Mother Brain anyway.
const SM_RULES = { logic: 'tournament', placement: 'split', race: 'true' };
// A Link to the Past's Original rules are alttpr's default preset, z3_settings_default; every online Z3 run is a tournament ROM
// (no spoiler). Its weekly is Fast Ganon with 2 crystals.
const Z3_RULES = { tournament: 'true' };
const Z3_WEEKLY = { goals: 'fast_ganon', tower_open: '2', ganon_open: '2', tournament: 'true' };
// Race presets besides Original, each its own original-kind table, keyed as core/ui's UiLadderPreset (docs/STANDALONE.md, Ladder presets).
// ALttP's follow SahasrahBot's presets/alttpr casualboots, standard and adkeys; Map Rando's are checked on time and rate only.
const PRESETS = {
  z3: {
    casual_boots: { name: 'Casual Boots', z3: { world_state: 'standard', weapons: 'assured', hints: 'off', tournament: 'true', start_boots: 'true' } },
    standard: { name: 'Standard', z3: { world_state: 'standard', hints: 'off', tournament: 'true' } },
    ad_keys: { name: 'AD Keys', z3: { goals: 'dungeons', dungeon_items: 'full', hints: 'off', tournament: 'true' } },
  },
  sm: {
    mr_s5: { name: 'Map Rando Season 5', sm: { generator: 'maprando', preset: 'Community Race Season 5' } },
    mr_beginner: { name: 'Map Rando Beginner', sm: { generator: 'maprando', preset: 'Default' } },
  },
};
// '' for Original, the key of a listed preset, or null for anything else.
const presetOf = (game, v) => v === undefined || v === null || v === '' ? '' : PRESETS[game] && Object.hasOwn(PRESETS[game], v) ? v : null;
const presetList = Object.fromEntries(Object.entries(PRESETS).map(([g, ps]) => [g, Object.entries(ps).map(([key, p]) => ({ key, name: p.name }))]));

// An Original run's seed as the client sends it: up to 9 digits, or 12 for a Map Rando preset (the seeds the games come with).
// the apps pick seeds up to 2^31-1 (10 digits); Map Rando presets take longer ones
const seedOk = (game, preset, seed) => preset && PRESETS[game][preset].sm ? /^\d{1,12}$/.test(String(seed || ''))
  : /^\d{1,10}$/.test(String(seed || '')) && Number(seed) <= 2147483647;

// The rules a ladder fixes, as the settings the checker rebuilds the seed from. Without a seed the checker keeps only its
// timing rules and holds the run.
function proofSettings(game, kind, period, seed, preset) {
  if (kind === 'daily') return dailyRoutes.settingsOf(period);
  if (kind === 'race') return period;   // a race hands in its own settings
  if (kind === 'original' && !seedOk(game, preset, seed)) return game === 'smz3' ? '{"nologic":1}' : JSON.stringify({ game, nologic: 1 });
  if (preset) return JSON.stringify({ game, seed: String(seed), ...PRESETS[game][preset], name: undefined });
  if (game === 'sm') return JSON.stringify({ game, seed: kind === 'original' ? String(seed) : seedFor(game, period), sm: SM_RULES });
  if (game === 'z3') return JSON.stringify({ game, seed: kind === 'original' ? String(seed) : seedFor(game, period), z3: kind === 'weekly' ? Z3_WEEKLY : Z3_RULES });
  const s = { seed: kind === 'original' ? String(seed) : seedFor(game, period) };
  if (game !== 'smz3') s.game = game;
  if (kind === 'weekly') Object.assign(s, { ganonCrystals: 2, ganonsTowerCrystals: 2, tourianBosses: 1 });
  return JSON.stringify(s);
}

// done(limits.BUSY) when the checker queue is full (must work: past MUST_WAITING): the caller answers 503 and the client retries.
function verifyProof(game, kind, period, b, timeMs, done, preset, must) {
  const settings = proofSettings(game, kind, period, b.seed, preset);
  const queued = limits.run(CHECKER, [String(timeMs)], { timeout: 60000, maxBuffer: 1 << 16 }, settings + '\n' + b.proof, (err, out) => {
    let v;
    try { v = JSON.parse(out); } catch (e) { return done('proof check failed'); }
    if (!v.ok) return done('proof refused: ' + v.reason);
    const verdict = { suspect: !!v.suspect, reason: v.reason, checks: v.checks };
    if (typeof v.smBits === 'string') return mapRandoLogic(settings, v.smBits, verdict, done);
    done(null, verdict);
  }, must);
  if (!queued) done(limits.BUSY);
}

// Map Rando's own logic (maprando.js) holds a run with over 1 in 10 checks out of logic. A finish waits MR_WAIT_MS (clients
// give up after 8 s); a later answer holds the stored run through verdict.onLate. A failed check leaves the time and rate rules.
const MR_WAIT_MS = 6000;
function mapRandoLogic(settings, bits, verdict, done) {
  let sent = false;
  const timer = setTimeout(() => { sent = true; verdict.late = true; done(null, verdict); }, MR_WAIT_MS);
  mapRandoRoutes.check(settings, bits, (err, inLogic) => {
    clearTimeout(timer);
    let hold = null;
    if (err && err.busy) hold = 'Map Rando logic not checked: its queue was full';
    else if (err) console.log('map rando logic check failed:', err.message);
    else {
      const out = inLogic.filter(x => !x).length;
      if (out * 10 > inLogic.length) hold = out + ' of ' + inLogic.length + ' checks out of logic';
    }
    if (hold) Object.assign(verdict, { suspect: true, reason: hold });
    if (!sent) return done(null, verdict);
    if (hold && verdict.onLate) verdict.onLate(hold);
  });
}

function send(res, code, body, type = 'application/json') {
  res.writeHead(code, { 'Content-Type': type + '; charset=utf-8', 'Access-Control-Allow-Origin': '*', 'Cache-Control': 'no-store',
    'X-Content-Type-Options': 'nosniff', 'Referrer-Policy': 'no-referrer',
    'Content-Security-Policy': "default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; connect-src 'self'; base-uri 'none'; frame-ancestors 'none'" });
  res.end(typeof body === 'string' ? body : JSON.stringify(body));
}

function readJson(req, res, then) {
  let size = 0, over = Number(req.headers['content-length']) > MAX_BODY; const chunks = [];
  req.on('data', c => { size += c.length; if (size > MAX_BODY) over = true; else if (!over) chunks.push(c); });
  req.on('end', () => {
    if (over) return send(res, 413, { error: 'too large' });   // drained (Caddy caps it at 1 MB), so the proxy gets an answer, not a 502
    let b; try { b = JSON.parse(Buffer.concat(chunks).toString('utf8')); } catch (e) { return send(res, 400, { error: 'bad json' }); }
    if (!b || typeof b !== 'object' || Array.isArray(b)) return send(res, 400, { error: 'bad json' });   // routes read b.x before onlyKeys
    then(b);
  });
}

// daily.js and race.js check proofs as (kind, period, b, timeMs, done): their settings come whole (a window's challenge, a
// room's settings) and carry their own game, so no ladder game is needed.
// A race's finish waits for a slot instead (must): its client does not send a refused finish again.
const verifyChallenge = (kind, period, b, timeMs, done) => verifyProof('smz3', kind, period, b, timeMs, done, undefined, kind === 'race');

const CLOCK_SHIFT = Number(process.env.DAILY_CLOCK_SHIFT_MS || 0);   // local tests only: moves the daily challenge's clock
// Every route but players.js sees a device's player id in place of its install id (players.js, PLAN_ROMM_SYNC.md).
let playerOf = install => install;
// A player counts for /api/stats only once a route took the request: a made-up id on a refusal or a 404 is not kept.
const heardIfOk = (res, install) => res.once('finish', () => { if (res.statusCode >= 200 && res.statusCode < 300) stats.heard(install); });
const HEARD_QUERY = new Set(['/api/daily', '/api/tokens', '/api/goals']);
const readPlayerJson = (req, res, then) => readJson(req, res, b => {
  if (b && typeof b.install === 'string') { b.install = playerOf(b.install); heardIfOk(res, b.install); }
  then(b);
});
const dailyRoutes = require('./daily')({ DIR, hmac, sign, signedBy, speedHold, send, readJson: readPlayerJson, onlyKeys, limited, clean, verifyProof: verifyChallenge, now: CLOCK_SHIFT ? () => Date.now() + CLOCK_SHIFT : undefined });

const goalRoutes = require('./goals')({ DIR, send, readJson: readPlayerJson, onlyKeys, limited, clean, daily: dailyRoutes });

const raceRoutes = require('./race')({ DIR, hmac, speedHold, send, readJson: readPlayerJson, onlyKeys, limited, clean, verifyProof: verifyChallenge });
const coopRoutes = require('./coop')({ hmac, send, readJson: readPlayerJson, onlyKeys, limited, clean });

const playerRoutes = require('./players')({ DIR, send, readJson, onlyKeys, limited, validInstall: dailyRoutes.validInstall });
playerOf = playerRoutes.of;
const stats = require('./stats')({ DIR, send, daily: dailyRoutes, runs: () => db.runs });

const mapRandoRoutes = require('./maprando')({ DIR, send, limited });

// The newest release, asked of GitHub at most every 15 minutes so the apps never hit its rate limit.
const RELEASES = 'doctor-utsugi/smz3-universe';
const release = { tag: '', at: 0 };
function refreshRelease() {
  if (Date.now() - release.at < 15 * 60 * 1000) return;
  release.at = Date.now();
  https.get({ host: 'api.github.com', path: `/repos/${RELEASES}/releases/latest`, headers: { 'User-Agent': 'smz3-ladder', Accept: 'application/vnd.github+json' } }, r => {
    let body = '';
    r.on('data', d => { body += d; });
    r.on('end', () => { try { const t = JSON.parse(body).tag_name; if (/^v\d+\.\d+(\.\d+)?$/.test(t)) release.tag = t; } catch (e) { /* keep the last one */ } });
  }).on('error', () => {});
}
refreshRelease();

const page = fs.readFileSync(path.join(__dirname, 'index.html'), 'utf8');
const periods = (game, kind) => [...new Set(db.runs.filter(r => gameOfRun(r) === game && r.kind === kind).map(periodOfRun).concat(periodNow(kind, Date.now())))].sort().reverse();

const server = http.createServer((req, res) => {
  const url = new URL(req.url, 'http://x');
  if (ALLOW.length && !ALLOW.some(p => (req.socket.remoteAddress || '').replace(/^::ffff:/, '').startsWith(p))) return req.socket.destroy();
  const ip = (req.headers['x-forwarded-for'] || req.socket.remoteAddress || '').split(',').pop().trim();   // the entry the proxy appended
  if (url.pathname.startsWith('/api/')) console.log(new Date().toISOString(), req.method, url.pathname);
  if (req.method === 'OPTIONS') return send(res, 204, '');
  if (req.method === 'GET' && url.pathname === '/') return send(res, 200, page, 'text/html');
  if (url.pathname === '/api/player' || url.pathname.startsWith('/api/player/') || url.pathname.startsWith('/api/sync/')) { if (playerRoutes(req, res, url, ip)) return; }
  if (url.searchParams.has('install')) {
    url.searchParams.set('install', playerOf(url.searchParams.get('install')));
    if (HEARD_QUERY.has(url.pathname)) heardIfOk(res, url.searchParams.get('install'));
  }
  if (url.pathname.startsWith('/api/daily') || url.pathname === '/api/tokens') { if (dailyRoutes(req, res, url, ip)) return; }
  if (url.pathname.startsWith('/api/goals')) { if (goalRoutes(req, res, url, ip)) return; }
  if (url.pathname.startsWith('/api/race/')) { if (raceRoutes(req, res, url, ip)) return; }
  if (url.pathname.startsWith('/api/coop/')) { if (coopRoutes(req, res, url, ip)) return; }
  if (url.pathname.startsWith('/api/maprando/')) { if (mapRandoRoutes(req, res, url, ip)) return; }
  if (req.method === 'GET' && url.pathname === '/download') {   // the short link the apps that cannot update themselves show
    res.writeHead(302, { Location: `https://github.com/${RELEASES}/releases/latest` });
    return res.end();
  }
  if (stats.routes(req, res, url)) return;
  if (req.method === 'GET' && url.pathname === '/api/version') {
    if (FAKE_TAG) return send(res, 200, { tag: FAKE_TAG, base: '' });   // nothing to download: the offer only
    refreshRelease();
    return send(res, 200, { tag: release.tag, base: release.tag ? `https://github.com/${RELEASES}/releases/download/${release.tag}/` : '' });
  }
  const qgame = gameOf(url.searchParams.get('game'));
  if (req.method === 'GET' && ['/api/monthly', '/api/weekly', '/api/ladder'].includes(url.pathname) && !qgame) return send(res, 400, { error: 'unknown game' });
  if (req.method === 'GET' && url.pathname === '/api/games') return send(res, 200, { games: GAMES, presets: presetList });
  if (req.method === 'GET' && ['/api/monthly', '/api/weekly', '/api/ladder'].includes(url.pathname) && limited('lb', ip, 1200)) return send(res, 429, { error: 'slow down' });
  if (req.method === 'GET' && url.pathname === '/api/monthly') {
    const month = monthOf(Date.now());
    return send(res, 200, board('m|' + qgame + '|' + month, () => ({ month, seed: seedFor(qgame, month), months: periods(qgame, 'monthly'), playing: playingNow(qgame, 'monthly', month) })));
  }
  if (req.method === 'GET' && url.pathname === '/api/weekly') {
    const week = weekOf(Date.now());
    return send(res, 200, board('w|' + qgame + '|' + week, () => ({ week, seed: seedFor(qgame, week), weeks: periods(qgame, 'weekly'), endsAt: weekEnd(Date.now()), playing: playingNow(qgame, 'weekly', week) })));
  }
  if (req.method === 'GET' && url.pathname === '/api/ladder') {
    const k = url.searchParams.get('kind');
    const kind = k === 'monthly' || k === 'weekly' ? k : 'original';
    if (kind === 'weekly') {
      const week = /^\d{4}-W\d{2}$/.test(url.searchParams.get('week') || '') ? url.searchParams.get('week') : weekOf(Date.now());
      return send(res, 200, board('lw|' + qgame + '|' + week, () => ({ kind, week, runs: ladder(qgame, kind, week) })));
    }
    const month = /^\d{4}-\d{2}$/.test(url.searchParams.get('month') || '') ? url.searchParams.get('month') : monthOf(Date.now());
    const preset = kind === 'original' ? presetOf(qgame, url.searchParams.get('preset')) : '';
    if (preset === null) return send(res, 400, { error: 'unknown preset' });
    return send(res, 200, board('l|' + qgame + '|' + kind + '|' + month + '|' + preset, () => ({ kind, month, preset: preset || undefined, runs: ladder(qgame, kind, month, preset) })));   // preset before runs: the clients drop a table no longer picked
  }
  if (req.method === 'POST' && url.pathname === '/api/start') {
    if (limited('s', ip, START_PER_HOUR)) return send(res, 429, { error: 'slow down' });
    return readPlayerJson(req, res, b => {
      const game = gameOf(b.game), preset = presetOf(game, b.preset);
      if (!onlyKeys(b, ['install', 'kind', 'game', 'preset']) || !game || !['original', 'monthly', 'weekly'].includes(b.kind) || !dailyRoutes.validInstall(b.install)) return send(res, 400, { error: 'invalid' });
      if (preset === null || (preset && b.kind !== 'original')) return send(res, 400, { error: 'unknown preset' });
      const now = Date.now(), month = periodNow(b.kind, now);
      const id = crypto.randomBytes(8).toString('hex');
      const body = [id, b.install, b.kind, month, now].concat(game === 'smz3' ? [] : [game], preset ? [preset] : []).join('.');   // tokens without a game are smz3, without a preset Original
      const seed = b.kind === 'original' ? undefined : seedFor(game, month);
      send(res, 200, { token: body + '.' + sign('ladder', body), seed });
    });
  }
  if (req.method === 'POST' && url.pathname === '/api/playing') {
    if (limited('p', ip, 60)) return send(res, 429, { error: 'slow down' });
    return readJson(req, res, b => {
      const parts = onlyKeys(b, ['token']) ? tokenParts(b.token) : null;
      if (!parts || (parts[2] !== 'monthly' && parts[2] !== 'weekly')) return send(res, 400, { error: 'invalid' });
      const game = parts.length >= 7 ? gameOf(parts[5]) : 'smz3';
      if (!game || used.has(parts[0]) || Date.now() - Number(parts[4]) > MAX_MS) return send(res, 200, { ok: true });   // finished or too old: not counted
      const key = game + ':' + parts[2] + ':' + parts[3];
      if (!live.has(key)) live.set(key, new Map());
      live.get(key).set(playerOf(parts[1]), Date.now());
      send(res, 200, { ok: true, playing: playingNow(game, parts[2], parts[3]) });
    });
  }
  if (req.method === 'POST' && url.pathname === '/api/finish') {
    if (limited('f', ip, FINISH_PER_HOUR)) return send(res, 429, { error: 'slow down' });
    return readJson(req, res, b => {
      if (!onlyKeys(b, ['token', 'timeMs', 'player', 'country', 'proof', 'seed']) || typeof b.token !== 'string' || typeof b.proof !== 'string' || b.proof.length > 12000) return send(res, 400, { error: 'invalid' });
      const parts = b.token.split('.');
      if (parts.length < 6 || parts.length > 8) return send(res, 400, { error: 'invalid' });
      if (!signedBy('ladder', parts.slice(0, -1).join('.'), parts[parts.length - 1], parts[4])) return send(res, 400, { error: 'invalid' });
      const [id, startedBy, kind, month, startedAt] = parts, install = playerOf(startedBy), game = parts.length >= 7 ? gameOf(parts[5]) : 'smz3';
      if (!['original', 'monthly', 'weekly'].includes(kind)) return send(res, 400, { error: 'invalid' });
      if (!game) return send(res, 400, { error: 'unknown game' });
      const preset = parts.length === 8 ? presetOf(game, parts[6]) : '';
      if ((!preset || kind !== 'original') && parts.length === 8) return send(res, 400, { error: 'unknown preset' });
      const timeMs = b.timeMs, elapsed = Date.now() - Number(startedAt);
      if (!Number.isInteger(timeMs) || timeMs < minMs(game, kind, preset) || timeMs > MAX_MS || timeMs > elapsed || elapsed > MAX_MS) return send(res, 400, { error: 'invalid time' });
      if (used.has(id)) return send(res, 200, { ok: true, duplicate: true });
      if (inflight.has(id)) return send(res, 409, { error: 'already being checked' });   // the apps send it again later
      inflight.add(id);
      verifyProof(game, kind, month, b, timeMs, (err, verdict) => {
        inflight.delete(id);
        if (err === limits.BUSY) { res.setHeader('Retry-After', '30'); return send(res, 503, { error: 'busy, try again soon' }); }
        if (err) { console.log('finish refused', game, kind, preset, timeMs, err); return send(res, 400, { error: 'not accepted' }); }
        if (used.has(id)) return send(res, 200, { ok: true, duplicate: true });
        used.add(id);
        const here = live.get(game + ':' + kind + ':' + month);
        if (here) here.delete(install);
        const sameTable = r => gameOfRun(r) === game && r.kind === kind && (r.preset || '') === preset && (kind === 'original' || periodOfRun(r) === month);
        const shown = db.runs.filter(r => !r.hold && sameTable(r));
        const best = Math.min(Infinity, ...shown.filter(r => r.install === install).map(r => r.timeMs));
        // No seed (older Android builds sent none over 9 digits): the checker could only judge its timing, so it waits for admin.js.
        const noSeed = kind === 'original' && !seedOk(game, preset, b.seed);
        const hold = noSeed ? 'no seed' : verdict.suspect ? verdict.reason
          : timeMs < best ? speedHold(shown.filter(r => r.install !== install).map(r => r.timeMs), timeMs) : null;
        if (hold) console.log('finish held', game, kind, preset, timeMs, hold);
        const mine = db.runs.findIndex(r => r.install === install && sameTable(r) && !r.hold === !hold);
        const entry = { game: game === 'smz3' ? undefined : game, kind, preset: preset || undefined, month: kind === 'monthly' ? month : undefined, period: kind === 'weekly' ? month : undefined, player: clean(b.player, 24) || 'Player', country: /^[A-Z]{2}$/.test(b.country) ? b.country : '', timeMs, finishedAt: Date.now(), install, hold: hold || undefined };
        if (mine < 0) db.runs.push(entry);
        else if (db.runs[mine].timeMs > timeMs) db.runs[mine] = entry;      // one entry per install and ladder: its best
        else { db.runs[mine].player = entry.player; db.runs[mine].country = entry.country; }
        save();
        if (verdict.late) verdict.onLate = reason => { if (db.runs.includes(entry) && !entry.hold) { entry.hold = reason; save(); } };
        const rank = hold ? 0 : ladder(game, kind, month, preset).findIndex(r => r.timeMs === timeMs) + 1;
        send(res, 200, { ok: true, rank, held: hold ? true : undefined });
      }, preset);
    });
  }
  send(res, 404, { error: 'not found' });
}).listen(PORT, HOST, () => console.log('smz3 ladder on ' + HOST + ':' + PORT + (ALLOW.length ? ' for ' + ALLOW.join(' ') : '')));
// Upgraded sockets (/api/coop/ws) leave these timers behind. Keep-alive outlasts Caddy's 2 min idle upstream pool, so Caddy
// never reuses a connection Node is closing.
server.headersTimeout = 15000;
server.requestTimeout = 60000;
server.keepAliveTimeout = 130000;
// The co-op fast channel; same address checks as the requests above
require('./coopws').attach(server, req => {
  if (ALLOW.length && !ALLOW.some(p => (req.socket.remoteAddress || '').replace(/^::ffff:/, '').startsWith(p))) return null;
  return (req.headers['x-forwarded-for'] || req.socket.remoteAddress || '').split(',').pop().trim();
}, t => {   // a co-op token, signed as coop.js signs it
  const p = String(t).split('.');
  if (p.length !== 3 || !/^[A-Za-z0-9-]{1,40}$/.test(p[0]) || !/^[A-Za-z0-9-]{1,40}$/.test(p[1])) return null;
  const want = Buffer.from(hmac('coop:' + p[0] + '.' + p[1])), sig = Buffer.from(p[2]);
  return sig.length === want.length && crypto.timingSafeEqual(sig, want) ? { id: p[0], pid: p[1] } : null;
});
