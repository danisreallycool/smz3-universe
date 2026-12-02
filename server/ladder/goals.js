// World goals: on the first of every month (UTC) the server picks a few goals out of goals-catalog.json that every player
// works on together until the month ends. A goal's target grows with what was played the month before. Whoever reached a
// goal's minimum counts in it; when the month ends, counting in n goals pays n(n+1)/2 gems, scaled by the share of those
// goals met (a goal missed pays half). Gems and the top 10 go only to installs with a daily finished in time that month or the one before. Each game has its own goals: SMZ3 draws from every group, ALttP from zelda and
// shared, Super Metroid from metroid and shared. A goal's targets.<game> is that game's starting target in place of target.
//   GET  /api/goals?install=&game=                   -> {month, game, endsAt, onlineOnly, goals, counted, gemsIfMet, last?, prev?}
// Each goal: {key, title, sprite, target, total, min, perRun, mine}; perRun is what one run can add (none: no cap).
//   POST /api/goals/report {install, run, online, counts, player?, country?} -> {ok}
// prev is the month before: its goals, each with the install's share and rank and its top 10 ("name|CC|count;..." in top).
// A report's game is its run id's first letter (z ALttP, m Super Metroid, else SMZ3). It carries a run's totals so far (not what changed): the server keeps the latest one per run, so a save state
// loaded on the device takes back what it undid. Each counter is capped per run, and an install reports so many runs a month.
const fs = require('fs');
const path = require('path');
const crypto = require('crypto');

const REPORTS_PER_HOUR = 40;
const ZERO_INSTALL = '00000000-0000-0000-0000-000000000000';   // every Windows player's id before 2026-11-25

module.exports = function goals(ctx) {
  const { DIR, send, readJson, onlyKeys, limited, clean, daily } = ctx;
  const clock = ctx.now || Date.now;
  const CATALOG = path.join(__dirname, 'goals-catalog.json');
  const OVERRIDE = path.join(DIR, 'goals-override.json');   // {"2026-11": [{key, target}], "z3:2026-11": ...}: a month set by hand
  const FILE = path.join(DIR, 'goals.json');

  // A month key is "YYYY-MM" for SMZ3 and "z3:YYYY-MM" / "sm:YYYY-MM" for the single games.
  // months[key] = {goals: [{key, target}], settled, paid: {install: gems}}; runs[key][install][run] = {counts, online, at}
  let db = { months: {}, runs: {}, players: {} };   // players[install] = {player, country}: the name the top 10 shows
  try { db = Object.assign(db, JSON.parse(fs.readFileSync(FILE, 'utf8'))); } catch (e) {}
  const GAMES = ['smz3', 'z3', 'sm'];
  const GROUPS = { smz3: ['zelda', 'metroid', 'shared'], z3: ['zelda', 'shared'], sm: ['metroid', 'shared'] };
  const keyOf = (game, ym) => game === 'smz3' ? ym : game + ':' + ym;
  const gameOfKey = k => k.includes(':') ? k.slice(0, k.indexOf(':')) : 'smz3';
  const ymOf = k => k.slice(-7);
  const spriteOf = (c, game) => (c.sprites && c.sprites[game]) || c.sprite;   // a shared goal can draw a game's own icon
  const gameOfRun = run => run[0] === 'z' ? 'z3' : run[0] === 'm' ? 'sm' : 'smz3';
  // Before the games had their own goals every run reported into SMZ3's month: unpaid months give the others back.
  for (const [k, byInst] of Object.entries(db.runs)) {
    if (k.includes(':') || (db.months[k] && db.months[k].settled)) continue;
    for (const [inst, runs] of Object.entries(byInst))
      for (const [run, r] of Object.entries(runs)) {
        const g = gameOfRun(run);
        if (g === 'smz3') continue;
        const to = (db.runs[keyOf(g, k)] = db.runs[keyOf(g, k)] || {});
        (to[inst] = to[inst] || {})[run] = r;
        delete runs[run];
      }
  }
  // Saved every few seconds when something changed, and on the way out.
  let dirty = false;
  const save = () => { dirty = true; };
  function flush() {
    if (!dirty) return;
    try {
      fs.writeFileSync(FILE + '.tmp', JSON.stringify(db));
      fs.renameSync(FILE + '.tmp', FILE);
      dirty = false;
    } catch (e) { console.log('goals.json not saved:', e.message); }
  }
  // A settled month's runs are only read while it is the month before (its World tab and the targets it sets).
  function prune(now) {
    const keep = monthOf(Date.UTC(new Date(now).getUTCFullYear(), new Date(now).getUTCMonth() - 1, 1));
    for (const k of Object.keys(db.runs)) if (ymOf(k) < keep && db.months[k] && db.months[k].settled) { delete db.runs[k]; dirty = true; }
    for (const i of Object.keys(db.players)) if (!Object.values(db.runs).some(by => by[i])) { delete db.players[i]; dirty = true; }   // names of installs with no kept run
  }
  setInterval(() => { prune(clock()); flush(); }, 5000).unref();
  process.on('exit', flush);
  for (const sig of ['SIGTERM', 'SIGINT']) process.once(sig, () => process.exit(0));   // exit runs every module's flush
  let catalog = null, catalogAt = 0;
  const readCatalog = () => {   // read again only when the file changes: it can be edited live
    const t = fs.statSync(CATALOG).mtimeMs;
    if (!catalog || t !== catalogAt) { catalog = JSON.parse(fs.readFileSync(CATALOG, 'utf8')); catalogAt = t; }
    return catalog;
  };

  const monthOf = t => new Date(t).toISOString().slice(0, 7);
  const monthEnd = k => Date.UTC(Number(ymOf(k).slice(0, 4)), Number(ymOf(k).slice(5, 7)), 1);
  const prevMonth = k => keyOf(gameOfKey(k), monthOf(Date.UTC(Number(ymOf(k).slice(0, 4)), Number(ymOf(k).slice(5, 7)) - 2, 1)));
  const round2 = v => { const p = Math.pow(10, Math.max(0, Math.floor(Math.log10(v)) - 1)); return Math.ceil(v / p) * p; };

  // Totals per key over the month's runs (online ones only when the catalog says so), and the daily challenges finished.
  function totals(m, cat, install) {
    const all = {}, mine = {};
    for (const [inst, runs] of Object.entries(db.runs[m] || {}))
      for (const r of Object.values(runs)) {
        if (cat.onlineOnly && !r.online) continue;
        for (const [k, v] of Object.entries(r.counts)) {
          all[k] = (all[k] || 0) + v;   // every install moves the world total (a report is capped by pace and perRun)
          if (inst === install) mine[k] = (mine[k] || 0) + v;
        }
      }
    const d = daily.finishesIn(ymOf(m), gameOfKey(m));
    all.daily = Object.values(d).reduce((a, b) => a + b, 0);
    if (install) mine.daily = d[install] || 0;
    return { all, mine, dailyBy: d };
  }

  function pick(m, cat) {
    let over = {};
    try { over = JSON.parse(fs.readFileSync(OVERRIDE, 'utf8')); } catch (e) {}
    if (Array.isArray(over[m])) return over[m].filter(g => cat.goals.some(c => c.key === g.key)).map(g => ({ key: g.key, target: Number(g.target) }));
    let seed = parseInt(crypto.createHash('sha256').update('goals:' + m).digest('hex').slice(0, 8), 16);
    const rnd = () => { seed = (seed * 1103515245 + 12345) >>> 0; return seed / 4294967296; };
    const game = gameOfKey(m), groups = GROUPS[game];
    const pool = cat.goals.filter(g => groups.includes(g.group) && (!g.games || g.games.includes(game))), chosen = [];
    const take = list => { if (!list.length) return; const g = list[Math.floor(rnd() * list.length)]; chosen.push(g); pool.splice(pool.indexOf(g), 1); };
    for (const group of groups) take(pool.filter(g => g.group === group));
    while (chosen.length < (cat.perMonth || 4) && pool.length) take(pool);
    const before = totals(prevMonth(m), cat).all;
    return chosen.map(g => ({ key: g.key, target: Math.max((g.targets && g.targets[game]) || g.target, before[g.key] ? round2(before[g.key] * (cat.growth || 1.1)) : 0) }));
  }

  function month(m, cat) {
    if (!db.months[m]) { db.months[m] = { goals: pick(m, cat), settled: false, paid: {} }; save(); }
    return db.months[m];
  }

  // What each install gave to key in month m, most first.
  function contributors(m, cat, key) {
    const by = {};
    if (cat.goals.find(c => c.key === key && c.server)) Object.assign(by, daily.finishesIn(ymOf(m), gameOfKey(m)));
    else {
      const ok = verified(m);
      for (const [inst, runs] of Object.entries(db.runs[m] || {})) if (ok.has(inst))
        for (const r of Object.values(runs)) if ((!cat.onlineOnly || r.online) && r.counts[key]) by[inst] = (by[inst] || 0) + r.counts[key];
    }
    return Object.entries(by).filter(([, n]) => n > 0).sort((a, b) => b[1] - a[1]);
  }
  const who = inst => db.players[inst] || daily.nameOf(inst) || { player: 'Player', country: '' };
  // Installs with a daily challenge finished in time (proof checked) in month m or the one before: only they get gems
  // and a place in a top 10, since a report itself proves nothing.
  const verifiedAt = new Map();   // m -> {at, set}: every goals read needs it, and it scans all daily results
  function verified(m) {
    const hit = verifiedAt.get(m);
    if (hit && clock() - hit.at < 30000) return hit.set;
    const out = new Set();
    for (const ym of [ymOf(m), ymOf(prevMonth(m))]) for (const g of GAMES) for (const i of Object.keys(daily.finishesIn(ym, g))) out.add(i);
    verifiedAt.set(m, { at: clock(), set: out });
    return out;
  }

  // The month before, as the World tab shows it once it is over.
  function previous(m, cat, install) {
    const pm = prevMonth(m), mo = db.months[pm];
    if (!mo) return undefined;
    const t = totals(pm, cat, install), p = payout(mo.goals, cat, t.mine, t.all);
    return {
      month: ymOf(pm), counted: p.counted, gems: mo.paid[install] || 0,
      goals: mo.goals.map(g => {
        const c = cat.goals.find(x => x.key === g.key) || {}, list = contributors(pm, cat, g.key), rank = list.findIndex(([i]) => i === install);
        return { key: g.key, title: c.title, sprite: spriteOf(c, gameOfKey(pm)), target: g.target, total: t.all[g.key] || 0, mine: t.mine[g.key] || 0,
          rank: rank + 1, players: list.length,
          top: list.slice(0, 10).map(([i, n]) => { const w = who(i); return `${w.player}|${w.country}|${n}`; }).join(';') };
      }),
    };
  }

  const triangle = n => n * (n + 1) / 2;
  function payout(goalsOf, cat, mine, all) {
    let counted = 0, met = 0;
    for (const g of goalsOf) {
      const c = cat.goals.find(x => x.key === g.key) || { min: 1 };
      if ((mine[g.key] || 0) >= c.min) { counted++; if ((all[g.key] || 0) >= g.target) met++; }
    }
    return { counted, gems: counted ? Math.round(triangle(counted) * (met + (counted - met) / 2) / counted) : 0, gemsIfMet: triangle(counted) };
  }

  // Months that have ended pay once.
  function settle(now, cat) {
    for (const [m, mo] of Object.entries(db.months)) {
      if (mo.settled || now < monthEnd(m)) continue;
      const t = totals(m, cat), installs = new Set([...Object.keys(db.runs[m] || {}), ...Object.keys(t.dailyBy)]), ok = verified(m);
      for (const inst of installs) {
        if (!ok.has(inst)) continue;
        const mine = totals(m, cat, inst).mine, p = payout(mo.goals, cat, mine, t.all);
        if (p.gems) { daily.grant(inst, 'goals-' + m, p.gems, 'world goals ' + m); mo.paid[inst] = p.gems; }
      }
      mo.settled = true;
      save();
    }
  }

  return function handle(req, res, url, ip) {
    const now = clock(), cat = readCatalog();
    settle(now, cat);
    if (req.method === 'GET' && url.pathname === '/api/goals') {
      if (limited('gg', ip, 1200)) return send(res, 429, { error: 'slow down' }), true;
      const install = url.searchParams.get('install'), game = url.searchParams.get('game') || 'smz3';
      if (!GAMES.includes(game)) return send(res, 400, { error: 'unknown game' }), true;
      const m = keyOf(game, monthOf(now)), mo = month(m, cat), t = totals(m, cat, daily.validInstall(install) ? install : null);
      const goals = mo.goals.map(g => {
        const c = cat.goals.find(x => x.key === g.key) || {};
        return { key: g.key, title: c.title, sprite: spriteOf(c, game), target: g.target, total: t.all[g.key] || 0, min: c.min, perRun: c.perRun, mine: t.mine[g.key] || 0 };
      });
      const p = payout(mo.goals, cat, t.mine, t.all), pm = db.months[prevMonth(m)];
      send(res, 200, { now, month: ymOf(m), game, endsAt: monthEnd(m), onlineOnly: !!cat.onlineOnly, goals, counted: p.counted, gemsIfMet: p.gemsIfMet,
        last: pm && pm.settled && install && pm.paid[install] ? { month: ymOf(prevMonth(m)), gems: pm.paid[install] } : undefined,
        prev: previous(m, cat, daily.validInstall(install) ? install : null) });
      return true;
    }
    if (req.method === 'POST' && url.pathname === '/api/goals/report') {
      if (limited('goals', ip, REPORTS_PER_HOUR)) return send(res, 429, { error: 'slow down' }), true;
      readJson(req, res, b => {
        if (!onlyKeys(b, ['install', 'run', 'online', 'counts', 'player', 'country']) || !daily.validInstall(b.install) || !/^(?!(?:__proto__|constructor|prototype)$)[A-Za-z0-9_-]{1,64}$/.test(String(b.run || '')) ||
            !b.counts || typeof b.counts !== 'object' || Array.isArray(b.counts)) return send(res, 400, { error: 'invalid' });
        const m = keyOf(gameOfRun(b.run), monthOf(now));
        const known = db.players[b.install] || Object.values(db.runs).some(by => by[b.install]);
        if (!known && limited('goals-new', ip, 5)) return send(res, 429, { error: 'slow down' });   // installs cost nothing to make
        const byInst = (db.runs[m] = db.runs[m] || {}), runs = (byInst[b.install] = byInst[b.install] || {});
        const first = runs[b.run] ? runs[b.run].first || runs[b.run].at : now;
        const pace = Math.min(1, (now - first + 5 * 60000) / (90 * 60000));   // a run gets to perRun over 90 minutes at the earliest
        if (!runs[b.run] && Object.keys(runs).length >= (cat.runsPerInstallPerMonth || 60)) return send(res, 429, { error: 'too many runs this month' });
        const counts = {}, before = ((db.runs[prevMonth(m)] || {})[b.install] || {})[b.run];   // a run begun last month: only what came since
        for (const [k, v] of Object.entries(b.counts)) {
          const c = cat.goals.find(x => x.key === k);
          if (!c || c.server) continue;
          const n = Math.floor(Number(v)) - (before ? before.counts[k] || 0 : 0);
          if (!(n > 0)) continue;
          counts[k] = Math.min(n, c.perRun ? Math.ceil(c.perRun * pace) : n);   // no more than one run can do by now
        }
        runs[b.run] = { counts, online: !!b.online, at: now, first };
        const zero = (db.runs[m] || {})[ZERO_INSTALL];   // the run reported before under the shared Windows id moves here
        if (zero && zero[b.run]) delete zero[b.run];
        if (b.player !== undefined) db.players[b.install] = { player: clean(b.player, 24) || 'Player', country: /^[A-Z]{2}$/.test(b.country) ? b.country : '' };
        save();
        send(res, 200, { ok: true });
      });
      return true;
    }
    return false;
  };
};
