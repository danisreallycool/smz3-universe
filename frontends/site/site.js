'use strict';
// smz3.com: one page with real routes (/downloads, /ladder/<game>, /credits; Caddy serves index.html for each),
// and the live data from the same-origin API (server/ladder). API text only ever goes in through textContent.
(function () {
  document.documentElement.classList.add('js');

  const $ = id => document.getElementById(id);
  const el = (tag, cls, text) => {
    const e = document.createElement(tag);
    if (cls) e.className = cls;
    if (text !== undefined) e.textContent = String(text);
    return e;
  };
  const UNAVAILABLE = 'Unavailable right now.';

  function getJson(url) {
    const ctl = new AbortController();
    const timer = setTimeout(() => ctl.abort(), 10000);
    return fetch(url, { signal: ctl.signal, credentials: 'omit', headers: { Accept: 'application/json' } })
      .then(r => { if (!r.ok) throw new Error('HTTP ' + r.status); return r.json(); })
      .finally(() => clearTimeout(timer));
  }

  const num = n => Number(n || 0).toLocaleString('en-US');
  const hms = ms => {
    const s = Math.max(0, Math.floor(ms / 1000));
    return Math.floor(s / 3600) + ':' + String(Math.floor(s / 60) % 60).padStart(2, '0') + ':' + String(s % 60).padStart(2, '0');
  };
  const hmsc = ms => hms(ms) + '.' + String(Math.floor((ms % 1000) / 10)).padStart(2, '0');
  function span(ms) {
    const m = Math.max(0, Math.ceil(ms / 60000));
    if (m >= 48 * 60) return Math.floor(m / 1440) + ' days';
    if (m >= 60) return Math.floor(m / 60) + 'h ' + String(m % 60).padStart(2, '0') + 'm';
    return m + ' min';
  }
  const flag = c => /^[A-Z]{2}$/.test(c || '') ? String.fromCodePoint(...[...c].map(x => 0x1F1E6 + x.charCodeAt(0) - 65)) : '';
  const day = t => new Date(t).toLocaleDateString(undefined, { day: 'numeric', month: 'short', year: 'numeric' });

  // ---------- icons (icons/<key>.png, made by tools/gen_site_icons.py from SMZ3 Cas' Sprites) ----------
  // A goal's sprite key ("boss/kraid") or a line of text ("Defeat Kholdstare", "Start with Titan's Mitt") -> an icon key.
  const IMG_Q = '';   // deploy.sh writes "?v=<hash of the icons and the logo>" here, so new pictures show at once
  const SPRITE_ICONS = {
    'boss/goldentorizo': 'goldentorizo', 'metroid/etank': 'energy-tank', 'metroid/missile': 'missile', 'zelda/rupee': 'rupee',
    'zelda/heart': 'heart', 'shared/items': 'chest', 'shared/portal': 'portal', 'shared/daily': 'daily', 'metroid/metroid': 'metroid',
  };
  const WORDS = [   // the first that the text contains wins, so the longer names come first
    ['mother brain', 'motherbrain'], ['spore spawn', 'sporespawn'], ['golden torizo', 'goldentorizo'], ['bomb torizo', 'goldentorizo'],
    ['super metroid bosses', 'motherbrain'], ['helmasaur', 'helmasaur'], ['kholdstare', 'kholdstare'], ['lanmola', 'lanmola'],
    ['titan', 'mitt'], ['power glove', 'glove'], ['master sword', 'master-sword'], ['tempered sword', 'master-sword'],
    ['golden sword', 'master-sword'], ["fighter's sword", 'sword'], ['super missile', 'super-missile'], ['power bomb', 'power-bomb'],
    ['energy tank', 'energy-tank'], ['reserve tank', 'reserve-tank'], ['morph bomb', 'morph-bombs'], ['morph ball', 'morph-ball'],
    ['morphing ball', 'morph-ball'], ['charge beam', 'charge-beam'], ['ice beam', 'ice-beam'], ['wave beam', 'wave-beam'],
    ['plasma beam', 'plasma-beam'], ['grappl', 'grapple'], ['x-ray', 'xray'], ['varia', 'varia'], ['gravity', 'gravity'],
    ['hi-jump', 'hijump'], ['speed booster', 'speed-booster'], ['space jump', 'space-jump'], ['screw attack', 'screw-attack'],
    ['spring ball', 'spring-ball'], ['spazer', 'spazer'], ['fire rod', 'fire-rod'], ['ice rod', 'ice-rod'], ['moon pearl', 'moon-pearl'],
    ['pegasus', 'boots'], ['boots', 'boots'], ['flippers', 'flippers'], ['cape', 'cape'], ['mirror', 'mirror'], ['flute', 'flute'],
    ['ocarina', 'flute'], ['bombos', 'bombos'], ['ether', 'ether'], ['quake', 'quake'], ['mudora', 'book'], ['somaria', 'somaria'],
    ['byrna', 'byrna'], ['hookshot', 'hookshot'], ['hammer', 'hammer'], ['lamp', 'lamp'], ['bow', 'bow'], ['bottle', 'bottle'],
    ['mushroom', 'mushroom'], ['powder', 'powder'], ['shovel', 'shovel'], ['net', 'net'], ['half magic', 'half-magic'],
    ['heart', 'heart'], ['rupee', 'rupee'], ['missile', 'missile'],
    ['kraid', 'kraid'], ['phantoon', 'phantoon'], ['draygon', 'draygon'], ['ridley', 'ridley'], ['crocomire', 'crocomire'],
    ['botwoon', 'botwoon'], ['agahnim', 'agahnim'], ['ganon', 'ganon'], ['armos', 'armos'], ['moldorm', 'moldorm'],
    ['arrghus', 'arrghus'], ['mothula', 'mothula'], ['blind', 'blind'], ['vitreous', 'vitreous'], ['trinexx', 'trinexx'],
    ['hinox', 'hinox'], ['keese', 'keese'], ['rope', 'rope'], ['pirate', 'pirate'], ['zoomer', 'zoomer'], ['sidehopper', 'sidehopper'],
    ['moblin', 'moblin'], ['octorok', 'octorok'], ['stalfos', 'stalfos'], ['lynel', 'lynel'], ['soldier', 'soldier'],
    ['maridia', 'gravity'], ['norfair', 'varia'], ['brinstar', 'morph-ball'], ['crateria', 'energy-tank'], ['wrecked ship', 'phantoon'],
    ['tourian', 'motherbrain'], ['death mountain', 'mitt'], ['dark world', 'moon-pearl'], ['pyramid', 'ganon'],
    ['enemies', 'sword'], ['sword', 'sword'],
  ];
  const ICONS = new Set(WORDS.map(w => w[1]).concat(Object.values(SPRITE_ICONS), ['chest', 'compass', 'map', 'daily', 'portal']));
  const WORD_RES = WORDS.map(([w, key]) => [new RegExp('\\b' + w.replace(/[.*+?^${}()|[\]\\]/g, '\\$&'), 'i'), key]);   // from a word's start: "escape" is no cape
  function iconFor(sprite, text) {
    if (sprite && SPRITE_ICONS[sprite]) return SPRITE_ICONS[sprite];
    const tail = sprite ? sprite.split('/').pop() : '';
    if (tail && ICONS.has(tail)) return tail;
    const t = String(text || '');
    for (const [re, key] of WORD_RES) if (re.test(t)) return key;
    if (sprite && sprite.startsWith('zelda/')) return 'sword';
    if (sprite && sprite.startsWith('metroid/')) return 'missile';
    return null;
  }
  function icon(key, cls) {
    if (!key) return null;
    const img = el('img', 'icon' + (cls ? ' ' + cls : ''));
    img.src = '/icons/' + key + '.png' + IMG_Q;
    img.alt = '';
    img.loading = 'lazy';
    img.decoding = 'async';
    return img;
  }
  function fillSlot(slot, key) { slot.replaceChildren(); const i = icon(key); if (i) slot.append(i); slot.hidden = !i; }
  document.querySelectorAll('.icon-slot[data-icon]').forEach(s => fillSlot(s, s.dataset.icon));

  // ---------- games ----------
  const GAMES = [
    { id: 'smz3', name: 'SMZ3', short: 'SMZ3', img: '/logo.png' + IMG_Q },
    { id: 'z3', name: 'A Link to the Past', short: 'ALttP', img: '/icons/link.png' + IMG_Q },
    { id: 'sm', name: 'Super Metroid', short: 'Super Metroid', img: '/icons/metroid.png' + IMG_Q },
  ];
  const gameOf = id => GAMES.find(g => g.id === id);
  let served = null;   // /api/games: {games, presets}, or null until it answers
  const gamesReady = getJson('/api/games').then(d => {
    served = { games: Array.isArray(d.games) ? d.games : ['smz3'], presets: d && typeof d.presets === 'object' && d.presets ? d.presets : {} };
  }).catch(() => { served = { games: ['smz3'], presets: {} }; });

  function gameButton(g, tag) {
    const b = el(tag, 'pill pill-game');
    const img = el('img', 'icon');
    img.src = g.img;
    img.alt = '';
    b.append(img, el('span', '', g.name));
    return b;
  }

  // ---------- routes ----------
  const panels = [...document.querySelectorAll('.panels > .panel')];
  const PANEL_OF = { '': 'games', about: 'about', downloads: 'downloads', ladder: 'ladder', rankings: 'ladder', faq: 'about', credits: 'credits', changelog: 'downloads' };

  function parse(loc) {
    const parts = loc.pathname.replace(/\/+$/, '').split('/').filter(Boolean);
    const panel = PANEL_OF[parts[0] || ''];
    if (!panel) return { panel: 'games', home: true };
    const r = { panel, home: !parts.length };
    if (parts[0] === 'faq' || parts[0] === 'changelog') r.anchor = parts[0];   // sections at the end of What is this? and Downloads
    if (panel === 'ladder') {
      r.game = gameOf(parts[1]) ? parts[1] : 'smz3';
      const q = new URLSearchParams(loc.search);
      r.table = q.get('table') || '';
      r.week = q.get('week') || '';
      r.month = q.get('month') || '';
      r.window = q.get('window') || '';
    }
    return r;
  }
  function pathOf(r) {
    if (r.anchor) return '/' + r.anchor;
    if (r.panel !== 'ladder') return r.home ? '/' : '/' + r.panel;
    const q = new URLSearchParams();
    for (const k of ['table', 'week', 'month', 'window']) if (r[k]) q.set(k, r[k]);
    return '/ladder' + (r.game && r.game !== 'smz3' ? '/' + r.game : '') + (q.toString() ? '?' + q : '');
  }

  let route = null;
  // the big hero and the live cards are the home page's; every other route starts at its panel, under the bar
  function show(r, scroll) {
    route = r;
    document.querySelectorAll('.home-only').forEach(e => { e.hidden = !r.home; });
    panels.forEach(p => { p.hidden = p.id !== r.panel; });
    document.querySelectorAll('.sections-nav a[data-tab]').forEach(a => {
      if (a.dataset.tab === r.panel) a.setAttribute('aria-current', 'page');
      else a.removeAttribute('aria-current');
    });
    const g = r.game && gameOf(r.game);
    document.title = r.panel === 'ladder' ? (g ? g.name + ' ladder' : 'Ladder') + ' · SMZ3 Universe'
      : r.home ? 'SMZ3 Universe' : (r.anchor === 'faq' ? 'FAQ' : r.anchor === 'changelog' ? 'Changelog' : r.panel === 'about' ? 'What is this?' : r.panel[0].toUpperCase() + r.panel.slice(1)) + ' · SMZ3 Universe';
    if (r.panel === 'ladder') showLadder();
    if (r.panel === 'downloads') loadChangelog();
    if (r.anchor) requestAnimationFrame(() => $(r.anchor).scrollIntoView());
    else if (scroll) window.scrollTo(0, 0);
  }
  function go(r, opts) {
    const url = pathOf(r);
    if (url !== location.pathname + location.search) history[opts && opts.replace ? 'replaceState' : 'pushState'](null, '', url);
    show(r, !(opts && opts.noScroll));
  }
  // links inside the site: no reload, the address changes and back/forward work
  document.addEventListener('click', e => {
    const a = e.target.closest && e.target.closest('a[href]');
    if (!a || e.defaultPrevented || e.button !== 0 || e.metaKey || e.ctrlKey || e.shiftKey || e.altKey || a.target) return;
    const u = new URL(a.href, location.href);
    if (u.origin !== location.origin || !(u.pathname === '/' || PANEL_OF[u.pathname.split('/')[1]])) return;
    e.preventDefault();
    const r = parse(u);
    go(r, { noScroll: a.dataset.noscroll !== undefined });
  });
  window.addEventListener('popstate', () => show(parse(location), false));

  // the narrow-screen menu: the button opens it, and following any of its links closes it
  const menu = $('site-menu'), menuBtn = document.querySelector('.menu-btn');
  const setMenu = open => { menu.classList.toggle('open', open); menuBtn.setAttribute('aria-expanded', open ? 'true' : 'false'); };
  menuBtn.addEventListener('click', () => setMenu(!menu.classList.contains('open')));
  menu.addEventListener('click', e => { if (e.target.closest('a')) setMenu(false); });

  // ---------- today: the daily and the world goals of one game ----------
  let todayGame = 'smz3';
  function drawTodayGames() {
    const box = $('today-games');
    box.replaceChildren();
    for (const g of GAMES) {
      if (served && !served.games.includes(g.id)) continue;
      const b = gameButton(g, 'button');
      b.type = 'button';
      b.setAttribute('aria-pressed', g.id === todayGame ? 'true' : 'false');
      b.addEventListener('click', () => { todayGame = g.id; drawTodayGames(); loadDaily(); loadGoals(); });
      box.append(b);
    }
  }

  let daily = null, clockShift = 0, refetching = false;   // clockShift: server time minus local time, so the countdown follows the server
  function renderDaily() {
    const left = $('daily-left'), goal = $('daily-goal'), meta = $('daily-meta'), start = $('daily-start');
    meta.replaceChildren();
    start.replaceChildren();
    fillSlot($('daily-icon'), null);
    if (!daily) {
      left.textContent = '';
      goal.replaceChildren(el('span', 'quiet', UNAVAILABLE));
      return;
    }
    const now = Date.now() + clockShift, cur = daily.current;
    const edge = cur ? cur.closesAt : daily.next && daily.next.opensAt;
    if (edge && now >= edge && !refetching) { refetching = true; setTimeout(loadDaily, 5000); }
    if (cur && now < cur.closesAt) {
      left.textContent = span(cur.closesAt - now) + ' left';
      goal.textContent = cur.goal || 'Today\'s challenge';
      fillSlot($('daily-icon'), iconFor(null, cur.goal) || 'daily');
      meta.append(el('span', 'live-badge', '● LIVE'));
      if (cur.difficulty) meta.append(el('span', '', cur.difficulty));
      if (cur.estimateMin) meta.append(el('span', '', 'about ' + cur.estimateMin + ' min'));
      const p = cur.players || {};
      if (p.now > 0) meta.append(el('span', '', num(p.now) + ' playing'));
      if (p.done > 0) meta.append(el('span', '', num(p.done) + ' finished'));
      if (!(p.now > 0) && !(p.done > 0) && p.started > 0) meta.append(el('span', '', num(p.started) + ' started'));
      chips(start, cur.start);
    } else if (daily.next && daily.next.opensAt) {
      left.textContent = now < daily.next.opensAt ? 'opens in ' + span(daily.next.opensAt - now) : 'opening';
      goal.textContent = 'The next window opens soon.';
      fillSlot($('daily-icon'), 'daily');
      meta.append(el('span', '', 'Three 4-hour windows a day: 06:00, 14:00 and 22:00 UTC'));
    } else {
      daily = null;
      renderDaily();
    }
  }
  // Which game an icon belongs to, for the tint of its item slot; chest, map, compass and the like belong to both.
  const SM_ICONS = new Set(['missile', 'super-missile', 'power-bomb', 'energy-tank', 'reserve-tank', 'morph-ball', 'morph-bombs',
    'charge-beam', 'ice-beam', 'wave-beam', 'spazer', 'plasma-beam', 'grapple', 'xray', 'varia', 'gravity', 'hijump',
    'speed-booster', 'space-jump', 'screw-attack', 'spring-ball', 'kraid', 'phantoon', 'draygon', 'ridley', 'sporespawn',
    'crocomire', 'botwoon', 'motherbrain', 'goldentorizo', 'metroid']);
  const BOTH_ICONS = new Set(['chest', 'map', 'compass', 'daily', 'portal']);
  const slotGame = key => !key || BOTH_ICONS.has(key) ? 'any' : SM_ICONS.has(key) ? 'sm' : 'z3';

  // "Start with Hammer", "Kraid already defeated": one item slot each
  function chips(box, list) {
    for (const s of Array.isArray(list) ? list : []) {
      const text = String(s).replace(/^Start with /, '');
      const done = /\s*already defeated$/i.test(text);
      const name = text.replace(/\s*already defeated$/i, '');
      const key = iconFor(null, text);
      const li = el('li', 'chip chip-' + slotGame(key) + (done ? ' chip-done' : ''));
      const slot = el('span', 'chip-box');
      const i = icon(key, 'icon-chip');
      if (i) slot.append(i);
      li.append(slot, el('span', 'chip-label', name));
      if (done) li.append(el('span', 'chip-tag', 'Defeated'));
      box.append(li);
    }
  }
  function loadDaily() {
    refetching = false;
    const asked = todayGame;
    getJson('/api/daily?game=' + asked).then(d => {
      if (!d || typeof d !== 'object') throw new Error('bad data');
      if (asked !== todayGame) return;
      daily = d;
      if (typeof d.now === 'number') clockShift = d.now - Date.now();
    }).catch(() => { if (asked === todayGame) daily = null; }).then(() => { if (asked === todayGame) renderDaily(); });
  }

  // the home's top 3 of each game's Original ladder, under the daily
  function loadTops() {
    gamesReady.then(() => Promise.all(GAMES.filter(g => served.games.includes(g.id)).map(g =>
      getJson(gq(g.id, '/api/ladder?kind=original')).then(d => [g, d && Array.isArray(d.runs) ? d.runs.slice(0, 3) : []], () => [g, null])
    ))).then(rows => $('tops').replaceChildren(...rows.map(([g, runs]) => {
      const card = el('section', 'card card-top');
      const head = el('div', 'card-head');
      const name = el('span', 'top-game');
      const img = el('img', 'icon');
      img.src = g.img;
      img.alt = '';
      name.append(img, document.createTextNode(g.name));
      const more = el('a', 'top-more', 'Ladder');
      more.href = pathOf({ panel: 'ladder', game: g.id });
      head.append(name, more);
      card.append(head);
      if (!runs) { card.append(el('p', 'quiet', 'The ladder is not reachable now.')); return card; }
      if (!runs.length) { card.append(el('p', 'quiet', 'No finished runs yet.')); return card; }
      const list = el('ol', 'top-list');
      runs.forEach((r, i) => {
        const li = el('li', 'top-row');
        const who = el('span', 'top-who');
        const f = flag(r.country);
        if (f) who.append(el('span', 'flag', f), document.createTextNode(' '));
        who.append(document.createTextNode(r.player || 'Player'));
        li.append(el('span', 'medal medal-' + (i + 1), i + 1), who, el('span', 'top-time', hmsc(Number(r.timeMs) || 0)));
        list.append(li);
      });
      card.append(list);
      return card;
    })));
  }

  function loadGoals() {
    const left = $('goals-left'), box = $('goals-list'), asked = todayGame;
    getJson('/api/goals?game=' + asked).then(d => {
      if (asked !== todayGame) return;
      if (!d || !Array.isArray(d.goals) || !d.goals.length) throw new Error('no goals');
      const now = typeof d.now === 'number' ? d.now : Date.now();
      left.textContent = typeof d.endsAt === 'number' ? span(d.endsAt - now) + ' left' : '';
      const ul = el('ul', 'goals-list');
      for (const g of d.goals) {
        const total = Math.max(0, Number(g.total) || 0), target = Math.max(1, Number(g.target) || 1);
        const li = el('li', 'goal');
        const i = icon(iconFor(g.sprite, g.title), 'icon-goal');
        const body = el('div', 'goal-body');
        const line = el('div', 'goal-line');
        line.append(el('span', 'goal-name', g.title || g.key || 'Goal'),
          el('span', 'goal-num' + (total >= target ? ' goal-met' : ''), num(total) + ' / ' + num(target)));
        const bar = el('progress', 'goal-bar');
        bar.max = target;
        bar.value = Math.min(total, target);
        bar.setAttribute('aria-label', (g.title || 'Goal') + ': ' + num(total) + ' of ' + num(target));
        body.append(line, bar);
        if (i) li.append(i); else li.append(el('span', 'icon icon-goal'));
        li.append(body);
        ul.append(li);
      }
      box.replaceChildren(ul);
    }).catch(() => {
      if (asked !== todayGame) return;
      left.textContent = '';
      box.replaceChildren(el('span', 'quiet', UNAVAILABLE));
    });
  }

  // ---------- downloads ----------
  // Each button points at the release page until GitHub confirms its file is in the release; then it links the file, and a
  // file the release does not have hides its button. If GitHub does not answer, the buttons keep the release page.
  function loadVersion() {
    getJson('/api/version').then(d => {
      const tag = typeof d.tag === 'string' ? d.tag : '', base = typeof d.base === 'string' ? d.base : '';
      if (!tag) throw new Error('no tag');
      $('dl-version').textContent = tag;
      if (!/^https:\/\/github\.com\/doctor-utsugi\/smz3-universe\/releases\/download\/[^/]+\/$/.test(base)) return;
      return getJson('https://api.github.com/repos/doctor-utsugi/smz3-universe/releases/tags/' + encodeURIComponent(tag)).then(r => {
        const have = new Set((Array.isArray(r.assets) ? r.assets : []).map(x => x && x.name));
        if (!have.size) return;
        document.querySelectorAll('a[data-asset]').forEach(a => {
          if (have.has(a.dataset.asset)) a.href = base + a.dataset.asset;
          else a.hidden = true;
        });
        document.querySelectorAll('.plat').forEach(p => {
          const links = p.querySelectorAll('a[data-asset]');
          if (links.length && [...links].every(a => a.hidden)) p.hidden = true;
        });
      }).catch(() => {});
    }).catch(() => { $('dl-version').textContent = 'see GitHub'; });
  }

  // ---------- changelog ----------
  // changelog.json is written by deploy.sh from docs/release-notes: [{version, date, notes}], newest first. The notes are
  // the release notes' markdown: ### headings, - items (wrapped lines start with two spaces), [links](https://...), `code`.
  function inline(text) {
    const out = document.createDocumentFragment(), re = /\[([^\]]+)\]\((https:\/\/[^)\s]+)\)|`([^`]+)`|\*\*([^*]+)\*\*/g;
    let at = 0, m;
    while ((m = re.exec(text))) {
      out.append(text.slice(at, m.index));
      if (m[1]) { const a = el('a', '', m[1]); a.href = m[2]; a.rel = 'noopener'; out.append(a); }
      else out.append(el(m[3] ? 'code' : 'strong', '', m[3] || m[4]));
      at = re.lastIndex;
    }
    out.append(text.slice(at));
    return out;
  }
  function notes(md) {
    const box = el('div', 'notes');
    let list = null, item = null, para = null;
    const flush = () => { list = item = para = null; };
    for (const raw of String(md).split('\n')) {
      const line = raw.trimEnd();
      if (!line.trim()) { flush(); continue; }
      if (line.startsWith('### ')) { flush(); box.append(el('h4', '', line.slice(4))); continue; }
      if (line.startsWith('- ')) {
        if (!list) { list = el('ul'); box.append(list); }
        item = { text: line.slice(2) };
        item.li = el('li'); list.append(item.li); item.li.append(inline(item.text));
        continue;
      }
      if (item && raw.startsWith('  ')) { item.text += ' ' + line.trim(); item.li.replaceChildren(inline(item.text)); continue; }
      if (para && !list) { para.text += ' ' + line.trim(); para.p.replaceChildren(inline(para.text)); continue; }
      list = item = null;
      para = { text: line.trim(), p: el('p') };
      para.p.append(inline(para.text)); box.append(para.p);
    }
    return box;
  }
  let changelogLoaded = false;
  function loadChangelog() {
    if (changelogLoaded) return;
    changelogLoaded = true;
    getJson('/changelog.json').then(list => {
      const box = $('changelog-list');
      box.replaceChildren();
      (Array.isArray(list) ? list : []).forEach((v, i) => {
        if (!v || typeof v.version !== 'string') return;
        const d = el('details');
        d.open = i === 0;
        const s = el('summary', '', v.version);
        if (typeof v.date === 'string' && v.date) s.append(el('span', 'quiet changelog-date', v.date));
        d.append(s, notes(v.notes || ''));
        box.append(d);
      });
    }).catch(() => { changelogLoaded = false; $('changelog-list').replaceChildren(el('p', 'quiet', UNAVAILABLE)); });
  }

  // ---------- ladder ----------
  const gq = (game, q) => q + (q.includes('?') ? '&' : '?') + 'game=' + encodeURIComponent(game);

  // A table of runs: rank (medals for the top three), player with flag and day, time.
  function runsTable(runs, opts) {
    if (!Array.isArray(runs) || !runs.length) return el('p', 'quiet ltable-empty', opts && opts.empty || 'No finished runs yet.');
    const wrap = el('div', 'table-wrap');
    const t = el('table', 'board');
    const head = el('tr');
    head.append(el('th', 'col-rank', opts && opts.noRank ? '' : '#'), el('th', '', 'Player'), el('th', 'col-time', 'Time'));
    head.querySelectorAll('th').forEach(th => th.setAttribute('scope', 'col'));
    const thead = el('thead');
    thead.append(head);
    const tb = el('tbody');
    runs.forEach((r, i) => {
      const tr = el('tr');
      const rank = el('td', 'rank');
      if (!(opts && opts.noRank)) rank.append(i < 3 ? el('span', 'medal medal-' + (i + 1), i + 1) : document.createTextNode(String(i + 1)));
      const who = el('td', 'player');
      const name = el('div', 'who');
      const f = flag(r.country);
      if (f) name.append(el('span', 'flag', f), document.createTextNode(' '));
      name.append(document.createTextNode(r.player || 'Player'));
      who.append(name);
      const sub = [];
      if (r.finishedAt) sub.push(day(r.finishedAt));
      if (Array.isArray(r.diff)) sub.push(...r.diff.map(String));
      if (sub.length) who.append(el('div', 'who-meta', sub.join(' · ')));
      tr.append(rank, who, el('td', 'time', hmsc(Number(r.timeMs) || 0)));
      tb.append(tr);
    });
    t.append(thead, tb);
    wrap.append(t);
    return wrap;
  }
  function setOptions(sel, values, current, label) {
    sel.replaceChildren(...values.map(v => { const o = el('option', '', label ? label(v) : v); o.value = v; return o; }));
    sel.value = values.includes(current) ? current : values[0] || '';
    sel.disabled = values.length < 2;
  }

  // the windows of the last four days that have opened: SMZ3's ids are the bare date and index, the others carry a prefix
  const HOURS = [6, 14, 22];
  function windowIds(game, now) {
    const pre = game === 'smz3' ? '' : game + '-';
    const out = [], d0 = new Date(now), base = Date.UTC(d0.getUTCFullYear(), d0.getUTCMonth(), d0.getUTCDate());
    for (let d = 0; d < 4; d++) for (let i = HOURS.length - 1; i >= 0; i--) {
      const t = base - d * 86400000;
      if (t + HOURS[i] * 3600000 <= now) out.push(pre + new Date(t).toISOString().slice(0, 10) + '-' + i);
    }
    return out;
  }
  const windowLabel = id => {
    const m = /(\d{4}-\d{2}-\d{2})-(\d)$/.exec(id);
    return m ? new Date(m[1] + 'T00:00:00Z').toLocaleDateString(undefined, { day: 'numeric', month: 'short', timeZone: 'UTC' }) + ', ' +
      String(HOURS[+m[2]]).padStart(2, '0') + ':00 UTC' : id;
  };

  function ladderGames() {
    const nav = $('ladder-games');
    nav.replaceChildren();
    for (const g of GAMES) {
      const live = !served || served.games.includes(g.id);
      if (!live) continue;
      const a = gameButton(g, 'a');
      a.href = pathOf({ panel: 'ladder', game: g.id });
      a.dataset.noscroll = '';
      if (g.id === route.game) a.setAttribute('aria-current', 'page');
      nav.append(a);
    }
  }

  function ladderTables(game) {
    const list = (served && served.presets[game]) || [];
    const box = $('l-tables');
    box.replaceChildren();
    const keys = [''].concat(list.map(p => p.key));
    if (!keys.includes(route.table)) route.table = '';
    if (list.length) for (const [key, name] of [['', 'Original']].concat(list.map(p => [p.key, p.name]))) {
      const a = el('a', 'pill', name);
      a.href = pathOf(Object.assign({}, route, { table: key }));
      a.dataset.noscroll = '';
      if (key === route.table) a.setAttribute('aria-current', 'true');
      box.append(a);
    }
    box.hidden = !list.length;
    const cur = list.find(p => p.key === route.table);
    $('l-orig-name').textContent = cur ? cur.name : 'Original';
    $('l-orig-hint').textContent = cur ? 'Race preset, all time' : 'Original rules, all time';
  }

  // one ladder load at a time; a newer one makes the older answers stale
  let ladderToken = 0, ladderTimer = null;
  const stale = token => token !== ladderToken || route.panel !== 'ladder';

  async function loadPeriods(token, game) {
    const [m, w] = await Promise.all([getJson(gq(game, '/api/monthly')), getJson(gq(game, '/api/weekly'))]);
    if (stale(token)) return;
    const msel = $('l-month'), wsel = $('l-week');
    setOptions(msel, Array.isArray(m.months) ? m.months : [], route.month || m.month);
    setOptions(wsel, Array.isArray(w.weeks) ? w.weeks : [], route.week || w.week);
    $('l-month-hint').textContent = msel.value === m.month && m.seed ? 'Seed ' + m.seed + ', for the whole month.' : 'One seed for the whole month.';
    $('l-week-hint').textContent = wsel.value === w.week && w.seed ? 'Seed ' + w.seed + (w.endsAt ? ' · ends ' + day(w.endsAt) : '') + '. Short run, fewer goals.' : 'Short run, fewer goals.';
    const [orig, week, month] = await Promise.all([
      getJson(gq(game, '/api/ladder?kind=original' + (route.table ? '&preset=' + encodeURIComponent(route.table) : ''))),
      wsel.value ? getJson(gq(game, '/api/ladder?kind=weekly&week=' + encodeURIComponent(wsel.value))) : { runs: [] },
      msel.value ? getJson(gq(game, '/api/ladder?kind=monthly&month=' + encodeURIComponent(msel.value))) : { runs: [] },
    ]);
    if (stale(token)) return;
    $('l-orig-table').replaceChildren(runsTable(orig.runs));
    $('l-week-table').replaceChildren(runsTable(week.runs));
    $('l-month-table').replaceChildren(runsTable(month.runs));
  }

  let ladderDaily = null, ladderShift = 0;
  async function loadLadderDaily(token, game) {
    const d = await getJson(gq(game, '/api/daily'));
    if (stale(token)) return;
    ladderDaily = d;
    ladderShift = typeof d.now === 'number' ? d.now - Date.now() : 0;
    const ids = windowIds(game, typeof d.now === 'number' ? d.now : Date.now());
    const sel = $('l-window');
    setOptions(sel, ids, route.window || (d.current && d.current.id) || ids[0], windowLabel);
    sel.disabled = ids.length < 2;
    const info = $('l-daily-info');
    info.replaceChildren();
    if (!sel.value) { $('l-daily-table').replaceChildren(el('p', 'quiet', 'No window has opened yet.')); return; }
    const t = await getJson(gq(game, '/api/daily/table?window=' + encodeURIComponent(sel.value)));
    if (stale(token)) return;
    const c = d.current && d.current.id === sel.value ? d.current : null;
    if (c) {
      const row = el('div', 'daily-body');
      const slot = el('span', 'icon-slot icon-big');
      fillSlot(slot, iconFor(null, c.goal) || 'daily');
      const text = el('div', 'daily-text');
      const meta = el('div', 'card-meta');
      meta.append(el('span', 'live-badge', '● LIVE'));
      if (c.difficulty) meta.append(el('span', '', c.difficulty));
      if (c.estimateMin) meta.append(el('span', '', 'about ' + c.estimateMin + ' min'));
      meta.append(el('span', 'clock', ''));
      text.append(el('div', 'card-main', c.goal || 'Daily challenge'), meta);
      row.append(slot, text);
      const ul = el('ul', 'chips');
      chips(ul, c.start);
      info.append(row);
      if (ul.children.length) info.append(ul);
    } else if (!d.current && sel.value === ids[0] && d.next) {
      const meta = el('div', 'card-meta');
      meta.append(el('span', 'clock', ''));
      info.append(meta);
    }
    const stats = el('div', 'card-meta lstats');
    stats.append(el('span', '', num(t.started) + ' started'), el('span', '', num(t.finished) + ' finished'));
    if (t.medianMs) stats.append(el('span', '', 'median ' + hmsc(t.medianMs)));
    info.append(stats);
    $('l-daily-table').replaceChildren(runsTable(t.runs, { empty: 'Nobody has finished this window yet.' }));
    const late = $('l-daily-late');
    late.replaceChildren();
    if (Array.isArray(t.late) && t.late.length) late.append(el('h4', 'late-title', 'After the window closed'), runsTable(t.late, { noRank: true }));
    tickLadder();
  }
  function tickLadder() {
    const c = document.querySelector('#l-daily-info .clock');
    if (!c || !ladderDaily) return;
    const now = Date.now() + ladderShift;
    if (ladderDaily.current && $('l-window').value === ladderDaily.current.id) {
      const left = ladderDaily.current.closesAt - now;
      c.textContent = left > 0 ? 'closes in ' + span(left) : 'closed';
      c.classList.toggle('soon', left < 15 * 60000);
    } else if (ladderDaily.next) c.textContent = 'the next window opens in ' + span(ladderDaily.next.opensAt - now);
  }

  async function showLadder() {
    const token = ++ladderToken;
    await gamesReady;
    if (stale(token)) return;
    if (served && !served.games.includes(route.game)) route.game = 'smz3';
    const game = route.game;
    ladderGames();
    ladderTables(game);
    $('l-daily').hidden = false;
    $('ladder-note').hidden = true;
    $('ladder-grid').hidden = false;
    const fail = id => () => { if (!stale(token)) $(id).replaceChildren(el('p', 'quiet', UNAVAILABLE)); };
    loadPeriods(token, game).catch(() => ['l-orig-table', 'l-week-table', 'l-month-table'].forEach(id => fail(id)()));
    loadLadderDaily(token, game).catch(fail('l-daily-table'));
    clearTimeout(ladderTimer);
    ladderTimer = setTimeout(function again() {
      if (route.panel !== 'ladder') return;
      const t = ladderToken;
      loadPeriods(t, route.game).catch(() => {});
      loadLadderDaily(t, route.game).catch(() => {});
      ladderTimer = setTimeout(again, 60000);
    }, 60000);
  }
  // the pickers change the address, so a chosen week, month or window is a link of its own
  for (const [id, key] of [['l-week', 'week'], ['l-month', 'month'], ['l-window', 'window']]) {
    $(id).addEventListener('change', e => go(Object.assign({}, route, { [key]: e.target.value }), { noScroll: true }));
  }

  // ---------- live counters (hidden while a number is 0) ----------
  function loadStats() {
    getJson('/api/stats').then(d => {
      const showN = (id, n) => { $(id + '-n').textContent = num(n); $(id).hidden = !(n > 0); return n > 0; };
      const any = [showN('live-online', d.online), showN('live-week', d.weekPlayers)].some(Boolean);
      $('live').hidden = !any;
    }).catch(() => { $('live').hidden = true; });
  }

  // ---------- start ----------
  // the old #section addresses become the routes
  const oldHash = location.hash.slice(1);
  if (location.pathname === '/' && oldHash && PANEL_OF[oldHash]) history.replaceState(null, '', pathOf({ panel: PANEL_OF[oldHash], game: 'smz3' }));
  const startRoute = parse(location);
  if (location.pathname.startsWith('/rankings')) history.replaceState(null, '', pathOf(startRoute));
  show(startRoute, false);
  drawTodayGames();
  gamesReady.then(drawTodayGames);

  loadStats();
  setInterval(loadStats, 60000);
  loadDaily();
  loadGoals();
  loadTops();
  setInterval(loadTops, 5 * 60000);
  loadVersion();
  setInterval(renderDaily, 30000);
  setInterval(loadDaily, 5 * 60000);
  setInterval(tickLadder, 1000);
})();
