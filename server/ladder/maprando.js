// GET /api/maprando/seed?settings=<preset names json>&seed=<n> -> BPS patch from the vanilla SM ROM, info in X-Seed-Info, for
// consoles that cannot build Map Rando (docs/STANDALONE.md); one build at a time, cached. Off without MAPRANDO_BIN/DATA/ROM.
// check(): Map Rando's logic for a finished run's proof, through the same one-at-a-time queue (server.js verifyProof).
const fs = require('fs');
const path = require('path');
const crypto = require('crypto');
const { execFile } = require('child_process');
const { net } = require('./limits');

const KEYS = ['preset', 'skill', 'items', 'qol', 'objectives'];
const NAME = /^[A-Za-z0-9 +.-]{1,40}$/;
const PER_HOUR = 20;       // seeds one address block may have built in an hour
const GETS_PER_HOUR = 60;  // cached patches one address block may download in an hour
// Seeds built in an hour in all: at 15-30 s each, one of the VM's two cores busy a quarter to a half of the time at most.
const ALL_PER_HOUR = 60;
const MAX_QUEUE = 4;
// Cloudflare drops a request it waited 100 s for: a build expected to take longer is answered 503 with Retry-After.
const MAX_WAIT_MS = 85000;
const KEEP = 300;   // patches and check caches kept on disk, the oldest go first

module.exports = function ({ DIR, send, limited }) {
  const { MAPRANDO_BIN: BIN, MAPRANDO_DATA: DATA, MAPRANDO_ROM: ROM } = process.env;
  const CACHE = path.join(DIR, 'maprando');
  const queue = [];
  let current = null, startedAt = 0;
  const took = { seed: 30000, check: 5000 };   // how long each kind of job has been taking, for the wait a request is told
  const built = [];   // when each seed of the last hour was queued

  // A job runs BIN with args (and input on stdin); done(err, last line of its output), as upstream also prints progress.
  function next() {
    if (current || !queue.length) return;
    const job = current = queue.shift(), at = startedAt = Date.now();
    const child = execFile(BIN, job.args, { timeout: 180000, maxBuffer: 1 << 20 }, (err, out) => {
      if (!err) took[job.kind] = Math.round(took[job.kind] * 0.7 + (Date.now() - at) * 0.3);
      current = null;
      job.done(err, err ? '' : out.trim().split('\n').pop());
      next();
    });
    child.stdin.on('error', () => {});
    child.stdin.end(job.input || '');
  }

  // The ms until job (one in the queue or running, or a new seed when null) is done.
  function eta(job) {
    let ms = current ? Math.max(1000, took[current.kind] - (Date.now() - startedAt)) : 0;
    if (job === current) return ms;
    for (const j of queue) { ms += took[j.kind]; if (j === job) return ms; }
    return ms + took.seed;
  }
  const jobs = () => (current ? [current] : []).concat(queue);
  const retryIn = ms => String(Math.min(900, Math.max(5, Math.ceil(ms / 1000))));
  function busy(res, ms, code = 503, why = 'busy, try again in a minute') {
    res.setHeader('Retry-After', retryIn(ms));
    send(res, code, { error: why });
  }

  function prune() {
    const files = fs.readdirSync(CACHE).filter(f => f.endsWith('.bps') || f.endsWith('.check.json'))
      .map(f => ({ f, t: fs.statSync(path.join(CACHE, f)).mtimeMs }));
    files.sort((a, b) => b.t - a.t).slice(KEEP).forEach(({ f }) => {
      fs.rmSync(path.join(CACHE, f), { force: true });
      fs.rmSync(path.join(CACHE, f + '.json'), { force: true });
    });
  }

  const cacheName = (settings, seed) => path.join(CACHE, crypto.createHash('sha1').update(settings + '#' + seed).digest('hex'));
  const crateSettings = sm => JSON.stringify(Object.fromEntries(KEYS.filter(k => typeof sm[k] === 'string').map(k => [k, sm[k]])));

  function reply(res, file) {
    const info = fs.readFileSync(file + '.json', 'utf8');
    res.writeHead(200, { 'Content-Type': 'application/octet-stream', 'X-Seed-Info': info, 'Access-Control-Allow-Origin': '*',
      'Access-Control-Expose-Headers': 'X-Seed-Info', 'Cache-Control': 'public, max-age=86400', 'X-Content-Type-Options': 'nosniff' });
    fs.createReadStream(file).pipe(res);
  }

  function routes(req, res, url, ip) {
    if (req.method !== 'GET' || url.pathname !== '/api/maprando/seed') return false;
    if (!BIN || !DATA || !ROM) return send(res, 404, { error: 'not available' }), true;
    let s;
    try { s = JSON.parse(url.searchParams.get('settings') || '{}'); } catch (e) { return send(res, 400, { error: 'bad settings' }), true; }
    const seed = url.searchParams.get('seed') || '';
    if (!s || typeof s !== 'object' || Array.isArray(s) || !Object.keys(s).every(k => KEYS.includes(k) && typeof s[k] === 'string' && NAME.test(s[k]))
        || !/^\d{1,15}$/.test(seed)) return send(res, 400, { error: 'bad settings' }), true;
    const settings = crateSettings(s);
    fs.mkdirSync(CACHE, { recursive: true });
    const file = cacheName(settings, seed) + '.bps';
    if (fs.existsSync(file)) {   // Cloudflare does not cache /api/, so every cached patch sent is egress
      if (limited('mg', ip, GETS_PER_HOUR)) return send(res, 429, { error: 'slow down' }), true;
      fs.utimes(file, new Date(), new Date(), () => {});
      return reply(res, file), true;
    }
    const done = err => err ? send(res, 422, { error: 'no seed' }) : reply(res, file);
    const waiting = jobs().find(j => j.file === file);
    if (waiting) {   // already being built: wait for it if that ends in time, else come back for the cached patch
      const ms = eta(waiting);
      if (ms > MAX_WAIT_MS) return busy(res, ms), true;
      return waiting.others.push(done), true;
    }
    const block = net(ip), mine = jobs().find(j => j.net === block);
    if (mine) return busy(res, eta(mine)), true;   // one seed at a time per address block
    if (queue.length >= MAX_QUEUE) return busy(res, eta(queue[0])), true;
    while (built.length && Date.now() - built[0] > 3600000) built.shift();
    if (built.length >= ALL_PER_HOUR) return busy(res, built[0] + 3600000 - Date.now(), 429, 'slow down'), true;
    if (limited('m', block, PER_HOUR)) return send(res, 429, { error: 'slow down' }), true;
    const tmp = file + '.part';
    const job = { kind: 'seed', file, net: block, args: [DATA, ROM, settings, seed, tmp, '--bps'], others: [] };
    job.done = (err, last) => {
      if (err) fs.rm(tmp, { force: true }, () => {});
      else { fs.renameSync(tmp, file); fs.writeFileSync(file + '.json', last); prune(); }
      job.others.forEach(f => f(err));
    };
    built.push(Date.now());
    queue.push(job);
    const ms = eta(job);
    if (ms > MAX_WAIT_MS) busy(res, ms);   // built all the same: the request made after Retry-After finds it cached
    else job.others.push(done);
    next();
    return true;
  }

  // A run's settings JSON (its "sm" object and seed) and the item bits of its cleared checks in order (smz3check's smBits)
  // -> done(err, [in logic or not, per check]). The seed's randomization is kept for the next finish of the same seed.
  routes.check = function (settingsJson, bits, done) {
    if (!BIN || !DATA || !ROM) return done(new Error('Map Rando is not available'));
    let s;
    try { s = JSON.parse(settingsJson); } catch (e) { return done(e); }
    const seed = String(s && s.seed || '');
    if (!s || !s.sm || typeof s.sm !== 'object' || !/^\d{1,15}$/.test(seed) || !/^[\d ]*$/.test(bits)) return done(new Error('bad settings'));
    const settings = crateSettings(s.sm);
    fs.mkdirSync(CACHE, { recursive: true });
    const file = cacheName(settings, seed) + '.check.json';
    if (queue.length >= MAX_QUEUE) return done(Object.assign(new Error('Map Rando queue full'), { busy: true }));
    queue.push({ kind: 'check', args: ['--check', DATA, ROM, settings, seed, file], input: bits, done: (err, last) => {
      if (err) return done(err);
      let v;
      try { v = JSON.parse(last); } catch (e) { return done(e); }
      fs.utimes(file, new Date(), new Date(), () => {});
      prune();
      done(null, String(v.inLogic || '').split(' ').filter(Boolean).map(x => x === '1'));
    } });
    next();
  };

  return routes;
};
