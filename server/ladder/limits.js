// Shared guards for the server's heavy work: the address block a client is counted by, and the few slots the helper
// programs (smz3check, smz3daily, smz3draft) run in, so a burst of finishes cannot start one process each.
const { execFile } = require('child_process');

const RUNNING = 4;    // helpers at once: a 2 OCPU VM keeps the rest of the server answering
const WAITING = 32;   // helpers queued behind them; past that run() refuses
const MUST_WAITING = 64;   // the hard cap, must work included: past it must work gets done(BUSY) instead of a slot
const BUSY = 'busy';

// IPv4 as it is; IPv6 cut to its /64, the block one home or one VPS gets, so rotating addresses inside it counts once.
function net(ip) {
  const a = String(ip || '').replace(/^::ffff:/, '').replace(/%.*$/, '').toLowerCase();
  if (!a.includes(':')) return a;
  let groups = a.split(':');
  if (a.includes('::')) {
    const [head, tail] = a.split('::');
    const h = head ? head.split(':') : [], t = tail ? tail.split(':') : [];
    const four = t.length && t[t.length - 1].includes('.') ? 1 : 0;   // an embedded IPv4 tail fills two groups
    groups = h.concat(Array(Math.max(0, 8 - h.length - t.length - four)).fill('0'), t);
  }
  return groups.slice(0, 4).map(g => g.replace(/^0+(?=.)/, '')).join(':') + '::/64';
}

let running = 0;
const queue = [];

// execFile(bin, args, opts) in a free slot, input written to its stdin; done(err, out). Returns false, running nothing,
// when the queue is full, unless must: that waits up to MUST_WAITING, then gets done(BUSY) on the next tick.
function run(bin, args, opts, input, done, must) {
  const go = () => {
    running++;
    const child = execFile(bin, args, opts, (err, out) => {
      running--;
      if (queue.length) queue.shift()();
      done(err, out);
    });
    if (input !== undefined) { child.stdin.on('error', () => {}); child.stdin.end(input); }
  };
  if (running < RUNNING) go();
  else if (!must && queue.length >= WAITING) return false;
  else if (queue.length >= MUST_WAITING) setImmediate(() => done(BUSY));
  else queue.push(go);
  return true;
}

// true when must work sent now would get BUSY, so a caller can answer busy before handing it in.
const full = () => running >= RUNNING && queue.length >= MUST_WAITING;

// An IPv6 address's /48, the most a free tunnel hands one person; null for IPv4.
function wide(ip) {
  const n = net(ip);
  return n.endsWith('::/64') ? n.split(':').slice(0, 3).join(':') + '::/48' : null;
}

module.exports = { net, wide, run, full, BUSY };
