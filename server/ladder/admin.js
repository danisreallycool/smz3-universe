// Moderation for the ladder, race and daily files. Run on the server, then restart the service so it reloads the files:
//   node admin.js list [held]                    every entry (or the held ones only), each with its id
//   node admin.js approve <id>                   publish a held entry (a daily one also gets its finish prize)
//   node admin.js remove <id>
//   node admin.js remove-install <id>            every entry of that installation in the same file
//   pm2 restart smz3-ladder
// Ids: L<n> for ladder.json's runs, R<table>:<n> for races.json's ladder tables, D<window>:<n> for daily.json's results.
// A held daily finish keeps its window's rank prizes back (daily.js REVIEW_MS) until it is approved or removed.
const fs = require('fs');
const path = require('path');
const { PRIZE } = require('./daily');
const DIR = process.env.LADDER_DIR || path.join(__dirname, 'data');
const files = { L: 'ladder.json', R: 'races.json', D: 'daily.json' };
const dbs = {};
const load = k => dbs[k] || (dbs[k] = (() => { try { return JSON.parse(fs.readFileSync(path.join(DIR, files[k]), 'utf8')); } catch (e) { return null; } })());
const write = k => fs.writeFileSync(path.join(DIR, files[k]), JSON.stringify(dbs[k]));
const [cmd, arg] = process.argv.slice(2);
const fmt = ms => `${Math.floor(ms / 3600000)}:${String(Math.floor(ms / 60000) % 60).padStart(2, '0')}:${String(Math.floor(ms / 1000) % 60).padStart(2, '0')}.${String(Math.floor(ms % 1000 / 10)).padStart(2, '0')}`;

// Every entry as {id, k (the file), r, what}.
function entries() {
  const out = [];
  const ladder = load('L'), races = load('R'), daily = load('D');
  if (ladder) ladder.runs.forEach((r, i) => out.push({ id: 'L' + i, k: 'L', r,
    what: (r.game || 'smz3') + '/' + r.kind + (r.preset ? '/' + r.preset : '') + ' ' + (r.month || r.period || '-') }));
  if (races) for (const [t, list] of Object.entries(races.ladder || {})) list.forEach((r, i) => out.push({ id: 'R' + t + ':' + i, k: 'R', r, what: 'race/' + t }));
  if (daily) for (const [w, list] of Object.entries(daily.results || {})) list.forEach((r, i) => out.push({ id: 'D' + w + ':' + i, k: 'D', r, what: 'daily/' + w + (r.late ? ' late' : '') }));
  return out;
}

function find(id) {
  if (/^\d+$/.test(String(id))) id = 'L' + id;   // the numbers older lists printed
  const e = entries().find(x => x.id === id);
  if (!e) { console.error('no such entry'); process.exit(1); }
  return e;
}

if (cmd === 'list') {
  for (const e of entries()) if (arg !== 'held' || e.r.hold)
    console.log(e.id, e.what, fmt(e.r.timeMs), e.r.country || '--', e.r.player, String(e.r.install).slice(0, 8), e.r.hold ? 'HELD: ' + e.r.hold : '');
} else if (cmd === 'approve') {
  const e = find(arg);
  if (!e.r.hold) { console.error('not held'); process.exit(1); }
  delete e.r.hold;
  if (e.k === 'D' && !e.r.late) {
    const db = dbs.D, w = e.id.slice(1, e.id.lastIndexOf(':')), t = db.tokens[e.r.install] || (db.tokens[e.r.install] = { balance: 0, history: [] });
    t.balance += PRIZE.finish;
    t.history.push({ at: Date.now(), window: w, amount: PRIZE.finish, why: 'finished' });
  }
  write(e.k);
  console.log('done, restart the service');
} else if (cmd === 'remove' || cmd === 'remove-install') {
  const e = find(arg);
  const drop = cmd === 'remove' ? x => x === e.r : x => x.install === e.r.install;
  if (e.k === 'L') dbs.L.runs = dbs.L.runs.filter(x => !drop(x));
  else if (e.k === 'R') for (const t of Object.keys(dbs.R.ladder)) dbs.R.ladder[t] = dbs.R.ladder[t].filter(x => !drop(x));
  else for (const w of Object.keys(dbs.D.results)) dbs.D.results[w] = dbs.D.results[w].filter(x => !drop(x));
  write(e.k);
  console.log('done, restart the service');
} else {
  console.error('usage: node admin.js list [held] | approve ID | remove ID | remove-install ID');
  process.exit(1);
}
