// SMZ3 web build: keeps each player's app data (runs, save states, settings, their ROMs) on this machine, one folder per
// Google login. Who is asking comes only from Cloudflare Access: the signed Cf-Access-Jwt-Assertion header, checked
// against the team's public keys and this app's audience tag. Without a valid one every call is 401, so a request that
// skips Cloudflare (the LAN port) can read or write nothing. No dependencies: plain Node.
'use strict';
const http = require('http');
const https = require('https');
const crypto = require('crypto');
const fs = require('fs');
const path = require('path');

const TEAM = process.env.ACCESS_TEAM;          // e.g. yourteam.cloudflareaccess.com
const AUD = process.env.ACCESS_AUD;            // the Access app's audience tag
const ROOT = process.env.SAVES_DIR || '/saves';
const CERTS = process.env.CERTS_URL || `https://${TEAM}/cdn-cgi/access/certs`;   // override for tests only
const QUOTA = (+process.env.QUOTA_MB || 2048) * 1048576;
const MAX_FILE = 64 * 1048576;
if (!TEAM || !AUD) { console.error('ACCESS_TEAM and ACCESS_AUD are required'); process.exit(1); }

// ---------- Access token ----------
let keys = {}, keysAt = 0;
function getJson(url) {
  return new Promise((ok, bad) => (url.startsWith('https:') ? https : http).get(url, r => {
    let b = ''; r.on('data', d => b += d); r.on('end', () => { try { ok(JSON.parse(b)); } catch (e) { bad(e); } });
  }).on('error', bad));
}
async function key(kid) {
  if (!keys[kid] && Date.now() - keysAt > 60000) {
    const j = await getJson(CERTS);
    keys = {}; keysAt = Date.now();
    for (const k of j.keys || []) keys[k.kid] = crypto.createPublicKey({ key: k, format: 'jwk' });
  }
  return keys[kid];
}
const b64 = s => Buffer.from(s.replace(/-/g, '+').replace(/_/g, '/'), 'base64');
async function who(req) {
  const t = req.headers['cf-access-jwt-assertion'];
  if (!t) return null;
  const [h, p, s] = t.split('.');
  if (!s) return null;
  let head, body;
  try { head = JSON.parse(b64(h)); body = JSON.parse(b64(p)); } catch (e) { return null; }
  if (head.alg !== 'RS256') return null;
  const k = await key(head.kid);
  if (!k || !crypto.verify('RSA-SHA256', Buffer.from(h + '.' + p), k, b64(s))) return null;
  const aud = [].concat(body.aud || []);
  const now = Date.now() / 1000;
  if (!aud.includes(AUD) || body.iss !== `https://${TEAM}` || !(body.exp > now) || (body.nbf && body.nbf > now + 60)) return null;
  const email = String(body.email || '').toLowerCase();
  return email && /^[^\s\/\\]+@[^\s\/\\]+$/.test(email) ? email : null;
}

// ---------- storage: ROOT/<email>/files/<path>, ROOT/<email>/index.json {path: {h, n, t}} ----------
function fnv(buf) {   // FNV-1a 32, the same as the page computes
  let h = 0x811c9dc5;
  for (let i = 0; i < buf.length; i++) { h ^= buf[i]; h = Math.imul(h, 0x01000193); }
  return (h >>> 0).toString(16).padStart(8, '0');
}
function safe(p) {   // a relative path inside the store, or null
  if (typeof p !== 'string' || !p || p.length > 400 || p.includes('\0') || p.includes('\\')) return null;
  const parts = p.split('/');
  if (parts.some(x => !x || x === '.' || x === '..')) return null;
  return parts.join('/');
}
const users = new Map();   // email -> {dir, index, chain}
function user(email) {
  let u = users.get(email);
  if (!u) {
    const dir = path.join(ROOT, email.replace(/[^a-z0-9@._+-]/g, '_'));
    fs.mkdirSync(path.join(dir, 'files'), { recursive: true });
    let index = {};
    try { index = JSON.parse(fs.readFileSync(path.join(dir, 'index.json'), 'utf8')); } catch (e) {}
    u = { dir, index, chain: Promise.resolve() };
    users.set(email, u);
  }
  return u;
}
function saveIndex(u) {
  const f = path.join(u.dir, 'index.json');
  fs.writeFileSync(f + '.tmp', JSON.stringify(u.index));
  fs.renameSync(f + '.tmp', f);
}
const used = u => Object.values(u.index).reduce((a, e) => a + e.n, 0);
function serial(u, fn) { const r = u.chain.then(fn); u.chain = r.catch(() => {}); return r; }

// ---------- HTTP ----------
function send(res, code, body, type) {
  const b = Buffer.isBuffer(body) ? body : Buffer.from(typeof body === 'string' ? body : JSON.stringify(body));
  res.writeHead(code, { 'Content-Type': type || 'application/json', 'Content-Length': b.length, 'Cache-Control': 'no-store' });
  res.end(b);
}
function readBody(req) {
  return new Promise((ok, bad) => {
    const parts = []; let n = 0;
    req.on('data', d => { n += d.length; if (n > MAX_FILE) { bad(new Error('too big')); req.destroy(); } else parts.push(d); });
    req.on('end', () => ok(Buffer.concat(parts))); req.on('error', bad);
  });
}

http.createServer(async (req, res) => {
  try {
    const url = new URL(req.url, 'http://x');
    const email = await who(req);
    if (!email) return send(res, 401, { error: 'not signed in through Cloudflare Access' });
    const u = user(email);
    if (url.pathname === '/api/me') return send(res, 200, { email, files: Object.keys(u.index).length, bytes: used(u), quota: QUOTA });
    if (url.pathname === '/api/files') return send(res, 200, u.index);
    if (url.pathname !== '/api/file') return send(res, 404, { error: 'no such call' });
    const p = safe(url.searchParams.get('p'));
    if (!p) return send(res, 400, { error: 'bad path' });
    const file = path.join(u.dir, 'files', p);
    if (req.method === 'GET') {
      if (!u.index[p]) return send(res, 404, { error: 'no such file' });
      return send(res, 200, fs.readFileSync(file), 'application/octet-stream');
    }
    if (req.method === 'PUT') {
      const data = await readBody(req);
      const t = +url.searchParams.get('t') || Date.now();
      return await serial(u, () => {
        const old = u.index[p] ? u.index[p].n : 0;
        if (used(u) - old + data.length > QUOTA) return send(res, 507, { error: 'storage quota reached' });
        fs.mkdirSync(path.dirname(file), { recursive: true });
        fs.writeFileSync(file + '.part', data);
        fs.renameSync(file + '.part', file);
        u.index[p] = { h: fnv(data), n: data.length, t };
        saveIndex(u);
        send(res, 200, u.index[p]);
      });
    }
    if (req.method === 'DELETE') {
      return await serial(u, () => {
        if (u.index[p]) { try { fs.unlinkSync(file); } catch (e) {} delete u.index[p]; saveIndex(u); }
        send(res, 200, {});
      });
    }
    send(res, 405, { error: 'method' });
  } catch (e) {
    console.error(e);
    if (!res.headersSent) send(res, 500, { error: String(e.message || e) });
  }
}).listen(8080, () => console.log('smz3 saves on :8080, store', ROOT));
