// Runs before the program starts (Emscripten --pre-js).
// - The app's store (runs, save states, settings, the base ROMs it copies) lives in the browser (IndexedDB), one store per
//   profile. Signed in through Cloudflare Access (a Google login), the profile is that login and the store is also kept on
//   the server (/api, save-server/server.js): loaded from it before the program starts, changes sent back every few
//   seconds, so any browser signed in as the same person sees the same runs. Not signed in (the LAN address), the store is
//   only this browser's, as before (/data).
// - /incoming is where the page puts ROMs the player picks or drops; the app takes them from there (pc_main.c).
// - The program sees HOME=<store>/home and XDG_DATA_HOME=<store>, so its files are under <store>/smz3.
var Module = typeof Module !== 'undefined' ? Module : {};
Module.preRun = Module.preRun || [];
Module.preRun.push(function () {
  // not sent to the server: scratch files, caches the app rebuilds, and the base ROMs when the site hands those out itself
  var SKIP = /^(tmp|derived)\//, sharedBase = false;
  var root = '/data', profile = null;   // root: the mount point (also the IndexedDB name); profile: the login's email
  var ready = false, synced = false, busy = false, cache = {}, base = {};
  var show = Module.smz3Profile || function () {};
  FS.mkdir('/incoming');
  addRunDependency('store');

  function fnv(b) {   // FNV-1a 32, as the server computes it
    var h = 0x811c9dc5;
    for (var i = 0; i < b.length; i++) { h ^= b[i]; h = Math.imul(h, 0x01000193); }
    return (h >>> 0).toString(16).padStart(8, '0');
  }
  function exists(p) { try { FS.stat(p); return true; } catch (e) { return false; } }
  function mount(at, done) {
    FS.mkdirTree(at);
    FS.mount(IDBFS, {}, at);
    FS.syncfs(true, function (err) { if (err) console.error('loading saved data failed', err); done(); });
  }
  // every file under <root>/smz3 as {path: {h: hash, n: size, m: mtime}}; files unchanged since the last look aren't read again
  function scan() {
    var out = {}, top = root + '/smz3';
    (function walk(dir, rel) {
      var names;
      try { names = FS.readdir(dir); } catch (e) { return; }
      names.forEach(function (name) {
        if (name === '.' || name === '..') return;
        var full = dir + '/' + name, r = rel ? rel + '/' + name : name, st = FS.stat(full);
        if (FS.isDir(st.mode)) return walk(full, r);
        if (SKIP.test(r) || (sharedBase && /^base\//.test(r)) || !FS.isFile(st.mode)) return;
        if (r.indexOf('sprites/') === 0 && bundled(r.slice(8), st.size)) return;   // the app's copy of a sprite the page ships
        var m = +st.mtime, c = cache[r];
        if (!c || c.m !== m || c.n !== st.size) c = cache[r] = { h: fnv(FS.readFile(full)), n: st.size, m: m };
        out[r] = c;
      });
    })(top, '');
    return out;
  }
  function bundled(rel, size) { try { return FS.stat('/sprites/' + rel).size === size; } catch (e) { return false; } }
  var key = function (e) { return e ? e.h + '/' + e.n : ''; };
  function saveBase() { FS.writeFile(root + '/sync.json', JSON.stringify(base)); }
  // api('files') lists the server's files; api('GET'|'PUT'|'DELETE', path, body, mtime) moves one
  function api(method, p, body, t) {
    var list = p == null;
    var u = list ? '/api/' + method : '/api/file?p=' + encodeURIComponent(p) + (t ? '&t=' + t : '');
    return fetch(u, list ? {} : { method: method, body: body, keepalive: !!body && body.length < 60000 }).then(function (r) {
      if (!r.ok) throw new Error(r.status);
      return method === 'GET' ? r.arrayBuffer() : r.json();
    });
  }

  // Before the program starts: take the server's copy of every file changed there since this browser last synced; when a
  // file changed on both sides since then, the newer one wins (the other side gets it on the next push).
  function pull() {
    return api('files').then(function (server) {
      var local = scan(), jobs = [];
      Object.keys(Object.assign({}, server, local, base)).forEach(function (p) {
        var L = key(local[p]), S = key(server[p]), B = base[p] || '';
        if (L === S) { if (S) base[p] = S; else delete base[p]; return; }
        var take = L === B || (S !== B && server[p] && local[p] && server[p].t > local[p].m);
        if (!take) return;   // changed only here, or newer here: push sends it
        var f = root + '/smz3/' + p;
        if (!S) { try { FS.unlink(f); } catch (e) {} delete base[p]; return; }
        jobs.push(api('GET', p).then(function (buf) {
          FS.mkdirTree(f.slice(0, f.lastIndexOf('/')));
          FS.writeFile(f, new Uint8Array(buf));
          FS.utime(f, server[p].t, server[p].t);
          base[p] = S;
        }));
      });
      return Promise.all(jobs);
    });
  }
  // Every few seconds: send files that changed here since the last sync, remove files deleted here
  function push() {
    if (!synced || busy) return Promise.resolve();
    busy = true;
    var local = scan(), work = Promise.resolve(), n = 0;
    Object.keys(local).forEach(function (p) {
      if (key(local[p]) === base[p]) return;
      n++;
      work = work.then(function () {
        var f = root + '/smz3/' + p, data;
        try { data = FS.readFile(f); } catch (e) { return; }   // gone meanwhile
        return api('PUT', p, data, +FS.stat(f).mtime).then(function (e) { base[p] = key(e); });
      });
    });
    Object.keys(base).forEach(function (p) {
      if (local[p]) return;
      n++;
      work = work.then(function () { return api('DELETE', p).then(function () { delete base[p]; }); });
    });
    if (n) show(profile, 'saving');
    return work.then(function () { if (n) { saveBase(); show(profile, 'saved'); } },
                     function (e) { saveBase(); show(profile, e.message === '507' ? 'full' : 'offline'); })
      .then(function () { busy = false; });
  }
  function keepLocal() {   // the browser's own copy (IndexedDB)
    FS.syncfs(false, function (err) { if (err) console.error('saving failed', err); });
  }
  function save() { if (ready) push().then(keepLocal); }
  Module.smz3Save = save;
  setInterval(save, 5000);
  document.addEventListener('visibilitychange', function () { if (document.hidden) save(); });
  window.addEventListener('pagehide', save);

  // Optional: a site that keeps the two base ROMs at /base-roms/{supermetroid,alttp}.sfc (a private deployment for people
  // who own them) hands them to every browser and profile, so nobody adds ROMs. Without that folder the page asks for them
  // as the PC app does. Either way config.txt (where the app remembers its ROMs, as full paths) names this store's copies:
  // the store's path differs between the profile and the not-signed-in store.
  function ensureBase() {
    var dir = root + '/smz3/base', names = ['supermetroid.sfc', 'alttp.sfc'];
    FS.mkdirTree(dir);
    return fetch('/base-roms/' + names[0], { method: 'HEAD' }).then(function (r) { sharedBase = r.ok; }, function () {})
      .then(function () {
        return Promise.all(names.map(function (n) {
          if (!sharedBase || exists(dir + '/' + n)) return;
          return fetch('/base-roms/' + n).then(function (r) {
            if (!r.ok) throw new Error(r.status);
            return r.arrayBuffer();
          }).then(function (b) { FS.writeFile(dir + '/' + n, new Uint8Array(b)); });
        }));
      })
      .then(function () {
        if (!exists(dir + '/' + names[0]) || !exists(dir + '/' + names[1])) return;
        var cfg = 'sm=' + dir + '/' + names[0] + '\nz3=' + dir + '/' + names[1] + '\n', f = root + '/smz3/config.txt', old = '';
        try { old = FS.readFile(f, { encoding: 'utf8' }); } catch (e) {}
        if (old !== cfg) FS.writeFile(f, cfg);
      })
      .catch(function (e) { console.error('getting the base ROMs failed', e); });
  }
  function start() {
    try { FS.mkdir(root + '/home'); } catch (e) {}
    ENV.HOME = root + '/home';
    ENV.XDG_DATA_HOME = root;
    ready = true;
    removeRunDependency('store');
  }
  fetch('/api/me').then(function (r) { return r.ok ? r.json() : null; }, function () { return null; }).then(function (me) {
    if (!me || !me.email) { show(null, 'local'); return mount('/data', function () { ensureBase().then(start); }); }
    profile = me.email;
    root = '/p/' + fnv(new TextEncoder().encode(profile));
    show(profile, 'loading');
    mount(root, function () {
      try { base = JSON.parse(FS.readFile(root + '/sync.json', { encoding: 'utf8' })); } catch (e) { base = {}; }
      // first visit of this profile in this browser, nothing on the server yet: bring over what this browser had before
      // profiles existed (the /data store), so the owner's earlier runs aren't left behind
      var fresh = !exists(root + '/smz3') && me.files === 0 && !localStorage.getItem('smz3-legacy-claimed');
      var legacy = fresh ? new Promise(function (ok) { mount('/data', ok); }).then(function () {
        if (!exists('/data/smz3')) return;
        (function copy(from, to) {
          FS.mkdirTree(to);
          FS.readdir(from).forEach(function (n) {
            if (n === '.' || n === '..') return;
            var st = FS.stat(from + '/' + n);
            if (FS.isDir(st.mode)) copy(from + '/' + n, to + '/' + n);
            else if (FS.isFile(st.mode)) FS.writeFile(to + '/' + n, FS.readFile(from + '/' + n));
          });
        })('/data/smz3', root + '/smz3');
        localStorage.setItem('smz3-legacy-claimed', profile);
      }) : Promise.resolve();
      legacy.then(ensureBase).then(pull).then(function () { saveBase(); show(profile, 'saved'); synced = true; },
        function (e) { console.error('loading from the server failed', e); show(profile, 'offline'); })
        .then(ensureBase).then(function () { start(); keepLocal(); });
    });
  });
});
// called by the page with File objects: copies each one into /incoming
Module.smz3AddFiles = function (files) {
  Array.prototype.forEach.call(files, function (f) {
    f.arrayBuffer().then(function (buf) {
      var name = f.name.replace(/[\/\\]/g, '_');
      FS.writeFile('/incoming/' + name, new Uint8Array(buf));
    });
  });
};
