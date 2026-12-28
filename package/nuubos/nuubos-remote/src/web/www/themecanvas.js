'use strict';
/* Theme Studio, on the canvas itself (docs/dev/theming.md "On the
 * canvas", the user 2026-12-28): the selection moved with the arrows as on
 * the console, the theme as it was, words written in place, the menu of
 * the right button, and what to check, said in words with its fix. */

/* --------------------------------------- the console's items and words */

/* The games of a system or a collection, fetched once. */
function tsScopeGames(scope) {
  const G = TS.games || {};
  if (!/^(system|collection):[A-Za-z0-9_.-]+$/.test(scope)) return null;
  G.by = G.by || {};
  if (G.by[scope] === undefined) {
    G.by[scope] = null;
    get('games', { scope }).then((r) => { G.by[scope] = rows(r.game).slice(0, 60).map(G.toGame).filter((x) => x.title); tsRepaint(); }).catch(() => { G.by[scope] = []; });
  }
  return G.by[scope];
}

const tsAtKey = (id, sec) => TS.page + '/' + id + (sec ? '/' + sec : '');
/* nuubOS's Home has a selection for each of its sections. */
const tsKeyOf = (e) => tsAtKey(e.id, tsIsRows(e) ? tsRowNow() : '');
const tsIndex = (e) => (TS.play && TS.at[tsKeyOf(e)]) || 0;
/* While the selection is moved only one list has it. */
const tsLit = (e) => !TS.play || !TS.play.list || TS.play.list === e.id;

/* What a list shows on this console ([] = the sample names). */
function tsItemsOf(e) {
  const G = TS.games || {};
  const bind = TS.page === 'game_list' ? 'games' : tsIsRows(e) ? tsRowNow() : !e.bind || e.bind === 'rows' ? 'recent' : e.bind;
  if (bind !== 'games') return G[bind] || [];
  let scope = TS.page === 'game_list' ? TS.openScope : e.scope || '';
  const f = /^follow:(.*)$/.exec(scope);
  if (f) {
    const l = tsScreen(tsVDoc(), TS.page).els.find((x) => x.id === f[1]);
    const it = l && l.id !== e.id ? tsItemsOf(l)[tsIndex(l)] : null;
    scope = it && it.scope ? it.scope : '';
  }
  const own = scope ? tsScopeGames(scope) : null;
  return own && own.length ? own : G.games || [];
}
/* The i-th one: past the end the canvas starts again, a selection moved by
 * hand stops there (null). */
function tsItemAt(e, i) {
  const l = tsItemsOf(e), n = l.length || TS_SAMPLE.length;
  if (TS.play && !e.wrap && (i < 0 || i >= n)) return null;
  const j = ((i % n) + n) % n;
  return l.length ? l[j] : { title: TS_SAMPLE[j] };
}

/* The list with the selection (the page's first one) and its item. */
function tsActiveList() {
  const els = tsScreen(tsVDoc(), TS.page).els.filter((e) => e.kind === 'list' && !e.hidden);
  return els.find((e) => TS.play && e.id === TS.play.list) || els[0] || null;
}
function tsFocusItem() {
  const l = tsActiveList();
  return l ? tsItemAt(l, tsIndex(l)) : null;
}
function tsGameNow() {
  const it = tsFocusItem();
  if (it && it.id) return it;
  return (TS.play && TS.play.game) || ((TS.games || {}).recent || [])[0] || {};
}
function tsSystemNow() {
  const it = tsFocusItem(), all = (TS.games || {}).systems || [];
  if (it && it.tile && it.scope) return it;
  return all.find((s) => it && it.sys && s.sys === it.sys) || all[0] || null;
}

/* A text's words as the console would write them now ('' = none known). */
function tsBindWords(bind) {
  const g = tsGameNow(), s = tsSystemNow(), l = tsActiveList();
  switch (bind) {
    case 'game.name': return g.title || '';
    case 'game.system': return g.system || '';
    case 'game.meta': return [g.year, g.genre, g.players].filter(Boolean).join(' · ');
    case 'game.last_played': return g.id ? agoText(g.last) : '';
    case 'game.playtime': return g.id ? playtimeText(g.time) : '';
    case 'game.year': return g.year || '';
    case 'game.genre': return g.genre || '';
    case 'game.players': return g.players || '';
    case 'system.name': return s ? s.title : '';
    case 'system.count': return s ? gamesText(s.count) : '';
    case 'section.title': return l ? tsListName(l) : '';
    case 'clock': return '12:34';
    case 'battery': return '87%';
    default: return '';
  }
}

/* --------------------------------------------- moving the selection */

function tsPlay(on) {
  TS.play = on ? { list: (tsActiveList() || {}).id || '', back: [], game: null } : null;
  if (on) { tsSelect(null); TL.part = null; TS.at = {}; } else TS.openScope = '';
  tsPaint();
  const st = TS.root && TS.root.querySelector('.ts-stage');
  if (on && st) st.focus({ preventScroll: true });
}

/* The columns a grid has on the console at this size. */
function tsCols(e, w, u) {
  if (!(TS.page === 'home' && e.bind && e.bind !== 'rows') && !tsLibEngine(e)) return Math.max(2, Math.round(w / (110 * u)));
  const gap = (e.gap === undefined ? 12 : Number(e.gap)) * u;
  return Number(e.columns) || (Array.isArray(e.item) ? Math.max(1, Math.floor((w + gap) / (Number(e.item[0]) * u + gap))) : 4);
}

function tsPlayMove(dir) {
  const o = tsVDoc();
  const [W, H] = TS_CLASSES[TS.cls];
  const spots = tsScreen(o, TS.page).els.filter((e) => tsEssential(e) && !e.hidden).map((e) => { const m = tsMerged(o, e, TS.cls); return { e: m, r: tsRect(m, W, H) }; });
  const cur = spots.find((x) => x.e.id === TS.play.list) || spots[0];
  if (!cur) return;
  const e = cur.e;
  const engine = e.kind === 'list' && ((TS.page === 'home' && e.bind && e.bind !== 'rows') || tsLibEngine(e));
  const lay = e.kind === 'actions' ? 'row' : engine ? e.layout || 'carousel' : e.bind === 'rows' ? 'row' : TS.page === 'start_game' ? 'list' : 'grid';
  const down = lay === 'list' || lay === 'wheel' || (['carousel', 'row'].includes(lay) && e.direction === 'vertical');
  const n = e.kind === 'actions' ? 5 : tsItemsOf(e).length || TS_SAMPLE.length;
  const cols = lay === 'grid' ? tsCols(e, cur.r.w, H / 480) : 1;
  const i = tsIndex(e);
  let j = null;
  if (lay === 'grid') {
    if (dir === 'left' && i % cols) j = i - 1;
    if (dir === 'right' && i % cols < cols - 1 && i + 1 < n) j = i + 1;
    if (dir === 'up' && i >= cols) j = i - cols;
    if (dir === 'down' && Math.floor(i / cols) < Math.floor((n - 1) / cols)) j = Math.min(n - 1, i + cols);
  } else if (['up', 'down'].includes(dir) === down) {
    j = i + (dir === 'left' || dir === 'up' ? -1 : 1);
    if (j < 0 || j >= n) j = e.wrap ? (j + n) % n : null;
  }
  TS.play.list = e.id;
  const names = tsIsRows(e) ? tsRowNames() : [], sec = names[names.indexOf(tsRowNow()) + (dir === 'down' ? 1 : dir === 'up' ? -1 : names.length)];
  if (j !== null) TS.at[tsKeyOf(e)] = j;
  else if (sec) TS.play.sec = sec;
  else {
    /* Out of the list: where its nav says, else the nearest one there. */
    const to = e.nav && spots.find((x) => x.e.id === e.nav[dir]);
    const mid = (r) => [r.x + r.w / 2, r.y + r.h / 2];
    const [cx, cy] = mid(cur.r);
    const far = (x) => {
      const [mx, my] = mid(x.r);
      const [main, cross] = { left: [cx - mx, my - cy], right: [mx - cx, my - cy], up: [cy - my, mx - cx], down: [my - cy, mx - cx] }[dir];
      return main > 4 ? main + 2 * Math.abs(cross) : Infinity;
    };
    const next = to || spots.filter((x) => x !== cur && far(x) < Infinity).sort((a, b) => far(a) - far(b))[0];
    if (next) TS.play.list = next.e.id;
  }
  tsPaint();
}

/* Enter: a system's or a collection's games, a game's details. */
function tsPlayOpen() {
  const it = tsFocusItem();
  const go2 = (page) => { TS.play.back.push({ page: TS.page, list: TS.play.list }); tsScene(page); TS.play.list = ''; tsPaint(); };
  if (TS.page === 'home' && it && it.scope) { TS.openScope = it.scope; TS.at = Object.fromEntries(Object.entries(TS.at).filter(([k]) => !k.startsWith('game_list/'))); go2('game_list'); }
  else if (['home', 'game_list'].includes(TS.page) && it && !it.tile) { TS.play.game = it; go2('game_details'); }
}
function tsPlayBack() {
  const b = TS.play.back.pop();
  if (!b) { tsPlay(false); return; }
  tsScene(b.page);
  TS.play.list = b.list;
  tsPaint();
}
document.addEventListener('keydown', (ev) => {
  if (!TS.play || !TS.root || !TS.root.isConnected || modalClose || TS_CARD.full || typing(ev.target) || ev.ctrlKey || ev.altKey || ev.metaKey) return;
  const dir = { ArrowLeft: 'left', ArrowRight: 'right', ArrowUp: 'up', ArrowDown: 'down' }[ev.key];
  if (!dir && !['Enter', 'Escape', 'Backspace'].includes(ev.key)) return;
  ev.preventDefault();
  ev.stopImmediatePropagation();
  if (dir) tsPlayMove(dir); else if (ev.key === 'Enter') tsPlayOpen(); else tsPlayBack();
}, true);
/* A click or a tap: the card under it takes the selection, twice opens. */
function tsPlayPoint(ev) {
  const el = ev.target.closest('.ts-el[data-id]'), card = ev.target.closest('[data-at]');
  if (!el || !card) return;
  const sec = card.dataset.sec || '', key = tsAtKey(el.dataset.id, sec);
  const at = Number(card.dataset.at), same = TS.play.list === el.dataset.id && (!sec || tsRowNow() === sec) && (TS.at[key] || 0) === at;
  TS.play.list = el.dataset.id;
  if (sec) TS.play.sec = sec;
  TS.at[key] = at;
  if (same) tsPlayOpen(); else tsPaint();
}

/* ------------------------------------------------- the canvas's bar */

function tsCanvasBar() {
  const zoom = (text, title, key, d) => h('button', { type: 'button', text, title, data: { key }, on: { click: () => tsZoom(d) } });
  const one = zoom('', C(695, 'Zoom') + ' 100%', 'ts-zoom-1', 0);
  one.append(h('b', { text: '100%' }));
  const before = h('button', { type: 'button', class: 'ts-cbtn ts-before', title: T('ts_before_hint'), data: { key: 'ts-before' } }, icon('compare'), h('span', { text: T('ts_before') }));
  const show = (on) => { const v = on ? TS.start : null; if (TS.peek !== v) { TS.peek = v; tsPaint(); } };
  before.addEventListener('pointerdown', (ev) => { ev.preventDefault(); before.setPointerCapture(ev.pointerId); show(true); });
  for (const t of ['pointerup', 'pointercancel', 'blur']) before.addEventListener(t, () => show(false));
  before.addEventListener('contextmenu', (ev) => ev.preventDefault());
  before.addEventListener('keydown', (ev) => { if (ev.key === ' ' || ev.key === 'Enter') { ev.preventDefault(); ev.stopPropagation(); show(true); } });
  before.addEventListener('keyup', () => show(false));
  return h('div', { class: 'ts-cbar' },
    h('div', { class: 'ts-seg ts-zoom', role: 'group', 'aria-label': C(695, 'Zoom') }, zoom('−', C(695, 'Zoom') + ' −', 'ts-zoom-out', -1), one, zoom('+', C(695, 'Zoom') + ' +', 'ts-zoom-in', 1)),
    h('button', { type: 'button', class: 'ts-cbtn ts-playbtn', title: T('ts_play_hint'), data: { key: 'ts-play' }, on: { click: () => tsPlay(!TS.play) } }, icon('gamepad'), h('span', { text: T('ts_play') })),
    before, h('span', { class: 'ts-hint ts-playhint', text: T('ts_play_hint') }));
}
function tsPaintCanvasBar(root) {
  const b = root.querySelector('.ts-playbtn');
  b.classList.toggle('on', !!TS.play);
  b.setAttribute('aria-pressed', TS.play ? 'true' : 'false');
  root.querySelector('.ts-playhint').hidden = !TS.play;
  root.querySelector('.ts-before').disabled = !TS.start || (TS.start === TE.json && !TS.peek);
  root.classList.toggle('ts-playing', !!TS.play);
}

/* --------------------------------------------- words written in place */

/* A second click on the same element, whatever was repainted between. */
function tsTapped(id) {
  const now = Date.now(), twice = TS.tap && TS.tap.id === id && now - TS.tap.t < 450;
  TS.tap = twice ? null : { id, t: now };
  if (!twice) return false;
  const e = tsScreen(tsVDoc(), TS.page).els.find((x) => x.id === id);
  if (!e) return false;
  if (e.kind === 'text' && !e.bind) { tsWrite(id); return true; }
  if (e.kind === 'list') { const b = TS.root.querySelector('.ts-right [data-key="ts-cd-open"]'); if (b) { b.click(); return true; } }
  return false;
}
function tsWrite(id) {
  tsSelect(id);
  tsPaint();
  const stage = TS.root.querySelector('.ts-view .ts-stage');
  const node = stage && stage.querySelector(`.ts-el[data-id="${CSS.escape(id)}"]`);
  const e = tsScreen(tsVDoc(), TS.page).els.find((x) => x.id === id);
  if (!node || !e) return;
  const span = node.querySelector('span'), cs = span ? getComputedStyle(span) : null;
  const input = h('input', { class: 'ts-write', type: 'text', value: e.text || '', maxlength: '200', 'aria-label': T('ts_text'), data: { key: 'ts-write' },
    style: `left:${node.style.left};top:${node.style.top};width:${node.style.width};height:${node.style.height};` + (cs ? `font-size:${cs.fontSize};font-weight:${cs.fontWeight};color:${cs.color};text-align:${e.align || 'left'}` : '') });
  if (cs) input.style.fontFamily = cs.fontFamily;
  let done = false;
  const end = (keep) => {
    if (done) return;
    done = true;
    const v = input.value;
    input.remove();
    if (keep && v.trim() && v !== e.text) tsEdit((x) => { const t = tsOwnEls(x, TS.page).find((y) => y.id === id); if (t) t.text = v; });
    else tsPaint();
  };
  for (const t of ['pointerdown', 'contextmenu']) input.addEventListener(t, (ev) => ev.stopPropagation());
  input.addEventListener('keydown', (ev) => {
    ev.stopPropagation();
    if (ev.key === 'Enter') end(true);
    if (ev.key === 'Escape') end(false);
  });
  input.addEventListener('blur', () => end(true));
  node.style.visibility = 'hidden';
  stage.append(input);
  input.focus();
  input.select();
}

/* ----------------------------------------------- the right button's menu */

function tsMenuClose() {
  const m = document.getElementById('ts-menu');
  if (!m) return;
  m.remove();
  const st = TS.root && TS.root.querySelector('.ts-view .ts-stage');
  if (st) st.focus({ preventScroll: true });
}
function tsMenu(ev) {
  ev.preventDefault();
  tsMenuClose();
  if (TS.play) return;
  const el = ev.target.closest && ev.target.closest('.ts-el[data-id]');
  const byKey = !ev.clientX && !ev.clientY;
  if (el && !tsSelIds().includes(el.dataset.id)) { TL.part = null; tsSelect(el.dataset.id); tsPaint(); }
  if (!el && !byKey) { tsSelect(null); tsPaint(); }
  const o = tsVDoc(), ids = tsSelIds();
  const e = ids.length === 1 ? tsScreen(o, TS.page).els.find((x) => x.id === ids[0]) : null;
  const els = tsScreen(o, TS.page).els;
  const at = e ? els.findIndex((x) => x.id === e.id) : -1;
  const it = (label, ic, fn, key, keys, off) => h('button', { type: 'button', role: 'menuitem', disabled: off ? true : null, data: { key: 'ts-m-' + key }, on: { click: () => { tsMenuClose(); fn(); } } },
    icon(ic), h('span', { text: label }), keys ? h('kbd', { text: keys }) : null);
  const canDel = ids.some((id) => { const x = els.find((y) => y.id === id); return x && tsCanDelete(o, x); });
  const parts = [
    ...(e && e.kind === 'text' && !e.bind ? [it(T('ts_write'), 'pen', () => tsWrite(e.id), 'write')] : []),
    ...(ids.length ? [it(C(615, 'Copy'), 'copy', tsCopy, 'copy', 'Ctrl+C'), it(T('ts_duplicate'), 'copy', tsDuplicate, 'dup', 'Ctrl+D')] : []),
    it(T('ts_paste'), 'paste', tsPaste, 'paste', 'Ctrl+V', !TS.clip),
    ...(e ? [it(T('ts_forward'), 'layer-group', () => tsMove(e.id, 1), 'up', '', at === els.length - 1), it(T('ts_backward'), 'layer-group', () => tsMove(e.id, -1), 'down', '', at === 0)] : []),
    ...(ids.length ? [it(T('ts_lock'), 'lock', () => { tsLock(ids, true); tsSelect(null); tsPaint(); }, 'lock'), it(C(618, 'Delete'), 'trash-can', () => tsDelete(), 'del', '', !canDel)] : []),
  ];
  const menu = h('div', { id: 'ts-menu', role: 'menu' }, ...parts);
  document.body.append(menu);
  const st = TS.root.querySelector('.ts-view .ts-stage').getBoundingClientRect();
  const x = byKey ? st.left + 40 : ev.clientX, y = byKey ? st.top + 40 : ev.clientY;
  const b = menu.getBoundingClientRect();
  Object.assign(menu.style, { left: Math.max(6, Math.min(x, window.innerWidth - b.width - 6)) + 'px', top: Math.max(6, Math.min(y, window.innerHeight - b.height - 6)) + 'px' });
  menu.addEventListener('contextmenu', (e2) => e2.preventDefault());
  menu.addEventListener('keydown', (e2) => {
    e2.stopPropagation();
    const l = [...menu.querySelectorAll('button:not(:disabled)')], i = l.indexOf(document.activeElement);
    if (e2.key === 'ArrowDown' || e2.key === 'ArrowUp') { e2.preventDefault(); l[(i + (e2.key === 'ArrowDown' ? 1 : -1) + l.length) % l.length].focus(); }
    if (e2.key === 'Escape' || e2.key === 'Tab') { e2.preventDefault(); tsMenuClose(); }
  });
  const first = menu.querySelector('button:not(:disabled)');
  if (first) first.focus({ preventScroll: true });
}
document.addEventListener('pointerdown', (ev) => { const m = document.getElementById('ts-menu'); if (m && !m.contains(ev.target)) m.remove(); }, true);
window.addEventListener('hashchange', () => { const m = document.getElementById('ts-menu'); if (m) m.remove(); TS.play = null; TS.peek = null; });

/* ------------------------------------------------------ what to check */

const tsRgb = (c) => { const m = /^#([0-9a-f]{2})([0-9a-f]{2})([0-9a-f]{2})/i.exec(c || ''); return m ? m.slice(1).map((x) => parseInt(x, 16)) : null; };
const tsHex = (r) => '#' + r.map((x) => Math.round(Math.max(0, Math.min(255, x))).toString(16).padStart(2, '0')).join('');
function tsLum(c) {
  const [r, g, b] = c.map((x) => { const v = x / 255; return v <= 0.03928 ? v / 12.92 : ((v + 0.055) / 1.055) ** 2.4; });
  return 0.2126 * r + 0.7152 * g + 0.0722 * b;
}
function tsContrast(a, b) {
  const x = tsRgb(a), y = tsRgb(b);
  if (!x || !y) return 21;
  const [l, d] = [tsLum(x), tsLum(y)].sort((p, q) => q - p);
  return (l + 0.05) / (d + 0.05);
}
/* The nearest colour to `c`, lighter or darker, read on all of `on`. */
function tsLegible(c, on, min) {
  const from = tsRgb(c) || [128, 128, 128];
  let best = null;
  for (const to of [[255, 255, 255], [0, 0, 0]]) {
    for (let t = 0; t <= 20; t++) {
      const v = tsHex(from.map((x, i) => x + (to[i] - x) * t / 20));
      if (on.every((b) => tsContrast(v, b) >= min)) { if (!best || t < best.t) best = { t, v }; break; }
    }
  }
  if (best) return best.v;
  const worst = (v) => Math.min(...on.map((b) => tsContrast(v, b)));
  return worst('#ffffff') >= worst('#000000') ? '#ffffff' : '#000000';
}

/* A picture's average colour; null until it is known. */
const TS_AVG = new Map();
function tsAverage(url) {
  if (TS_AVG.has(url)) return TS_AVG.get(url);
  TS_AVG.set(url, null);
  const im = new Image();
  im.onload = () => {
    try {
      const c = document.createElement('canvas');
      c.width = c.height = 8;
      const x = c.getContext('2d');
      x.drawImage(im, 0, 0, 8, 8);
      const d = x.getImageData(0, 0, 8, 8).data;
      const s = [0, 0, 0];
      for (let i = 0; i < d.length; i += 4) for (let j = 0; j < 3; j++) s[j] += d[i + j] / 64;
      TS_AVG.set(url, tsHex(s));
    } catch (e) { return; }
    tsPaintIssues();
  };
  im.src = url;
  return null;
}

/* What is behind the middle of an element: colours, or null = unknown. */
function tsBehind(o, els, i, colors) {
  const [W, H] = TS_CLASSES[TS.cls];
  const r = tsRect(els[i], W, H), x = r.x + r.w / 2, y = r.y + r.h / 2;
  for (let j = i - 1; j >= 0; j--) {
    const e = els[j];
    if (e.hidden || (e.opacity !== undefined && Number(e.opacity) < 0.6) || e.shape === 'line') continue;
    const b = tsRect(e, W, H);
    if (x < b.x || x > b.x + b.w || y < b.y || y > b.y + b.h) continue;
    if (e.kind === 'rect') {
      const f = tsColor(e.fill, colors) || colors.surface;
      if (f.length > 7 && parseInt(f.slice(7), 16) < 153) continue;
      return [f, e.gradient ? tsColor(e.fill2, colors) || f : f];
    }
    if (e.kind === 'image' && e.image) { const a = tsAverage(img(THEMES_EDIT + '/' + TS.id + '/' + e.image, 600)); return a ? [a] : null; }
    if (['cover', 'backdrop', 'list', 'image', 'save_preview'].includes(e.kind)) return null;
  }
  const bg = tlComp(o, 'background').cur;
  if (bg.variant === 'gradient') return [tsColor(bg.from, colors) || colors.background, tsColor(bg.to, colors) || colors.surface];
  if (bg.variant === 'image' && bg.image) {
    if (!(o.components && o.components.background && o.components.background.image)) return null;
    const a = tsAverage(img(THEMES_EDIT + '/' + TS.id + '/' + bg.image, 960));
    return a ? [tsHex(tsRgb(a).map((v) => v * (1 - (Number(bg.dim) || 0))))] : null;
  }
  return [colors.background];
}

/* Texts of the scene on view that are hard to read where they are. */
function tsFaint(o, colors) {
  if (tsSceneOf(TS.scene).kind !== 'layout' || TL.mode === 'live') return [];
  const els = tsScreen(o, TS.page).els.map((e) => tsMerged(o, e, TS.cls));
  return els.flatMap((e, i) => {
    if (!['text', 'clock', 'description', 'caption'].includes(e.kind) || e.hidden || e.text_shadow) return [];
    const ink = tsColor(e.color, colors) || (e.kind === 'description' ? colors['text-secondary'] : colors.text);
    const fs = Number(e.font_size) || 16;
    const min = fs >= 24 || (fs >= 18 && Number(e.weight) >= 700) ? 3 : 4.5;
    const on = tsBehind(o, els, i, colors);
    if (!on || on.every((b) => tsContrast(ink, b) >= min)) return [];
    return [{ kind: 'ti_contrast', page: TS.page, id: e.id, fix: () => tsEdit((x) => { const t = tsOwnEls(x, TS.page).find((y) => y.id === e.id); if (t) t.color = tsLegible(ink, on, min); }) }];
  });
}

const TS_ISSUE = { contrast: 'ti_contrast', readability: 'ti_small', offscreen: 'ti_off', asset: 'ti_asset', budget: 'ti_big', syntax: 'ti_syntax', manifest: 'ti_syntax', format: 'ti_syntax',
  json: 'ti_syntax', essential: 'ti_essential', incompatible: 'te_e_new', min_nuubos: 'te_e_new' };
/* One line of the theme compiler: what it is about, where, and its fix. */
function tsIssueOf(line) {
  const m = /^(ERR|WARN) (?:([a-z_]+)(?=:? ))?:? ?(.*)$/.exec(line);
  if (!m) return null;
  const known = m[2] && (m[1] === 'ERR' || TS_ISSUE[m[2]]);
  const text = known ? m[3] : line.replace(/^(ERR|WARN) /, '');
  const q = { raw: line, bad: m[1] === 'ERR', kind: (known && TS_ISSUE[m[2]]) || (/contrast/.test(text) ? 'ti_contrast' : /ignored/.test(text) ? 'ti_ignored' : 'ti_value') };
  const el = /\b(home|game_list|game_details|start_game)\/([\w-]+)/.exec(text);
  const mood = /^mood (\S+): (\S+) on (\S+) contrast [\d.]+, needs ([\d.]+)/.exec(text);
  const part = /^([a-z_]+)\.([a-z_0-9]+)/.exec(text);
  if (el) {
    Object.assign(q, { page: el[1], id: el[2] });
    const cls = (/ at (\d+:\d+)/.exec(text) || [])[1];
    const px = /text of ([\d.]+) px .*at least ([\d.]+)/.exec(text);
    if (q.kind === 'ti_small' && px) q.need = Number(px[2]) / Math.max(0.1, Number(px[1]));
    if (q.kind === 'ti_off' && TS_CLASSES[cls]) q.at = [cls];
  } else if (mood) {
    q.token = mood[2];
    q.fix = () => tsEdit((x) => { const c = tsColors(x); (x.moods[mood[1]] || teMood(x)).colors[mood[2]] = tsLegible(c[mood[2]], [c[mood[3]]], Number(mood[4])); });
  } else if (part && TL_SCHEMA[part[1]]) {
    q.part = part[1];
    const w = /contrast [\d.]+ with ([a-z-]+) \(at least ([\d.]+)/.exec(text);
    if (w) q.fix = () => tsEdit((x) => { const c = tsColors(x), p = (x.components || {})[part[1]]; if (p) p[part[2]] = tsLegible(tsColor(p[part[2]], c) || c.text, [c[w[1]] || c.background], Number(w[2])); });
  }
  return q;
}
/* An element back inside the screen, on each shape where it is not. */
function tsPullIn(id, shapes) {
  const cls = TS.cls, scope = TS.scope;
  tsEdit((x) => {
    const e0 = tsOwnEls(x, TS.page).find((y) => y.id === id);
    if (!e0) return;
    for (const c of shapes) {
      const [W, H] = TS_CLASSES[c];
      TS.cls = c;
      TS.scope = c === TS_BASE ? 'all' : 'one';
      const e = tsMerged(x, e0, c), r = tsRect(e, W, H);
      r.w = Math.min(r.w, W); r.h = Math.min(r.h, H);
      r.x = Math.max(0, Math.min(r.x, W - r.w)); r.y = Math.max(0, Math.min(r.y, H - r.h));
      tsSetGeometry(x, id, tsGeometry(e, r, W, H));
    }
    TS.cls = cls;
    TS.scope = scope;
  });
}

/* All there is to check, one line for each thing. */
function tsIssues() {
  if (!teObj()) return [];
  const o = tsVDoc(), out = [];
  for (const q of [...list(TE.lines).map(tsIssueOf).filter(Boolean), ...tsFaint(o, tsColors(o))]) {
    const same = q.id && out.find((x) => x.kind === q.kind && x.id === q.id && x.page === q.page);
    if (same) { if (q.need) same.need = Math.max(same.need || 0, q.need); if (q.at) same.at = [...new Set([...(same.at || []), ...q.at])]; continue; }
    out.push(q);
  }
  for (const q of out) {
    if (q.need) q.fix = () => tsEdit((x) => { const t = tsOwnEls(x, TS.page).find((y) => y.id === q.id); if (t) t.font_size = Math.ceil((Number(t.font_size) || (t.kind === 'description' ? 14 : 16)) * q.need); });
    if (q.at) q.fix = () => tsPullIn(q.id, q.at);
  }
  return out;
}
function tsIssueGo(q) {
  if (TL.mode === 'live') tlMode('shapes');
  if (q.page) { if (TS.scene !== q.page) tsScene(q.page); TL.part = null; tsSelect(q.id); } else if (q.part || q.token) {
    if (TS.scene !== 'style' && !(q.part && tsSceneOf(TS.scene).parts.includes(q.part))) tsScene(q.part === 'section_title' ? 'settings' : 'style');
    tsSelect(null);
    TL.part = q.part || null;
  }
  tsPaint();
}
function tsIssueWhere(q) {
  if (q.token) return tsTokenName(q.token);
  if (q.part) return tlPartName(q.part);
  if (!q.page) return '';
  const e = tsScreen(tsVDoc(), q.page).els.find((x) => x.id === q.id);
  const name = !e ? q.id : e.kind === 'list' ? tsListName(e) : e.text || (tsKindOf(e) ? tsKindOf(e).label() : q.id);
  return tsSceneOf(q.page).label() + ' · ' + name;
}
function tsIssueRow(q, i) {
  return h('div', { class: 'ts-issue' + (q.bad ? ' bad' : ''), title: q.raw || null },
    h('button', { type: 'button', class: 'ts-issue-go', data: { key: 'ts-ig-' + i }, disabled: q.page || q.part || q.token ? null : true, on: { click: () => { const d = TS.root.querySelector('.ts-issues'); if (d) d.open = false; tsIssueGo(q); } } },
      h('b', { text: T(q.kind) }), h('span', { text: tsIssueWhere(q) || (q.raw || '').replace(/^(ERR|WARN) /, '') })),
    q.fix ? h('button', { type: 'button', class: 'btn small', text: T('ts_fix'), data: { key: 'ts-if-' + i }, on: { click: () => { tsIssueGo(q); q.fix(); } } }) : null);
}
function tsPaintIssues() {
  const d = TS.root && TS.root.querySelector('.ts-issues');
  if (!d || TS.peek) return;
  const l = tsIssues();
  d.hidden = !l.length;
  if (!l.length) d.open = false;
  d.classList.toggle('bad', l.some((q) => q.bad));
  d.querySelector('summary b').textContent = String(l.length);
  d.querySelector('.ts-pages').replaceChildren(h('h3', { text: T('ti_title') }), ...l.map(tsIssueRow));
  /* The chosen element says it in its own panel too. */
  const right = TS.root.querySelector('.ts-right');
  right.querySelectorAll('.ts-issue').forEach((n) => n.remove());
  if (TS.sel && tsSelIds().length === 1) right.prepend(...l.map((q, i) => [q, i]).filter(([q]) => q.id === TS.sel && q.page === TS.page).map(([q, i]) => { const n = tsIssueRow(q, 'p' + i); return n; }));
}

/* The left column: what can be added, or the layers. */
function tsLeft(add, layers) {
  const tab = tsStored('left') === 'layers' ? 'layers' : 'add';
  const b = (k, text) => h('button', { type: 'button', class: tab === k ? 'on' : '', text, 'aria-pressed': tab === k ? 'true' : 'false', data: { key: 'ts-tab-' + k }, on: { click: () => { tsStore('left', k === 'add' ? null : k); TS.root.querySelector('.ts-left').scrollTop = 0; tsPaint(); } } });
  const n = layers[1] ? layers[1].children.length : 0;
  return [h('div', { class: 'ts-seg ts-tabs' }, b('add', T('ts_add')), b('layers', T('ts_layers') + ' ' + n)),
    h('div', { class: 'ts-tab', hidden: tab === 'add' ? null : true }, ...add), h('div', { class: 'ts-tab', hidden: tab === 'layers' ? null : true }, ...layers.slice(1))];
}
