'use strict';
/* Theme Studio, what is around the canvas (docs/dev/theming.md "Studio
 * tools", the user 2026-12-28): the console's own games and shape on the
 * canvas, several elements at once (align, copy, lock), the short panel,
 * versions, details, export / import and the start of a new theme. */

const tsStored = (k) => { try { return localStorage.getItem('nuubos.studio.' + k); } catch (e) { return null; } };
const tsStore = (k, v) => { try { if (v === null) localStorage.removeItem('nuubos.studio.' + k); else localStorage.setItem('nuubos.studio.' + k, v); } catch (e) { /* this visit only */ } };

/* A picture's or sound's file in the theme: a new name each time, so the
 * browser never shows the one it replaces and a saved version keeps its
 * own (nuubos-themectl open clears the ones no longer named). */
const tsFileName = (base, ext) => base + '-' + Date.now().toString(36).slice(-8) + '.' + ext;

/* ------------------------------------------ the console on the canvas */

/* The library, once a visit: the cards show the user's own games. */
async function tsLoadGames() {
  if (TS.games) return;
  TS.games = {};
  try {
    const lib = await get('library');
    const sys = rows(lib.system);
    const name = new Map(sys.map((s) => [s[0], s[1]]));
    /* id system title cover aspect last time available fav year players genre */
    const game = (g) => ({ id: g[0], sys: g[1], last: g[5], time: g[6], title: g[2] || '', cover: g[3] || '', system: name.get(g[1]) || g[1] || '', year: g[9] || '', players: g[10] || '', genre: g[11] || '', aspect: Number(g[4]) > 20 ? Number(g[4]) / 1000 : Number(g[4]) || 0 });
    const keep = (l) => l.filter((x) => x.title);
    TS.games = {
      toGame: game,
      recent: keep(rows(lib.recent).map(game)),
      systems: keep(sys.map((s) => ({ scope: 'system:' + s[0], sys: s[0], count: s[2], title: s[1], color: s[4] || '', icon: s[5] || '', tile: true }))),
      collections: keep(rows(lib.collection).map((c) => ({ scope: 'collection:' + c[0], count: c[2], title: c[1], cover: c[3] || '', tile: !c[3] }))),
      apps: keep(rows(lib.app).map((a) => ({ title: a[1], icon: a[2] || '', tile: true }))),
    };
    const first = rows(lib.recent)[0] || [];
    const id = first[1] || (sys[0] || [])[0];
    if (id) TS.games.games = keep(rows((await get('games', { scope: 'system:' + id })).game).slice(0, 24).map(game));
  } catch (e) { /* the sample names stay */ }
  tsRepaint();
}

/* A text bound to a game or a card, in the item's own words ('' = none). */
function tsItemWords(it, bind) {
  if (!it) return '';
  switch (String(bind || '').split('.')[1]) {
    case 'title': case 'name': return it.title || '';
    case 'system': return it.system || '';
    case 'detail': return it.count !== undefined ? gamesText(it.count) : it.system || '';
    case 'last_played': return it.id ? agoText(it.last) : '';
    case 'playtime': return it.id ? playtimeText(it.time) : '';
    default: return '';
  }
}
/* Its picture inside a card: the cover, or a system's colour, icon, name. */
function tsItemArt(it, w, hh) {
  if (it && it.cover) return h('img', { class: 'ts-gart', src: img(it.cover, 320), alt: '', draggable: 'false', loading: 'lazy' });
  /* Without a cover the console writes the game's name. */
  if (!it || !(it.tile || 'cover' in it)) return null;
  return h('span', { class: 'ts-gtile', style: (/^#[0-9a-f]{3,8}$/i.test(it.color || '') ? `background:${it.color};` : '') + `font-size:${Math.max(7, Math.min(w * 0.13, hh * 0.16))}px` },
    it.icon ? h('img', { src: img(it.icon, 160), alt: '', draggable: 'false' }) : null, h('b', { text: it.title }));
}

/* The canvas starts in the console's own screen shape (requirement 2 of
 * theming.md): the last one known at once, then what the console says. */
async function tsConsoleShape() {
  const known = tsStored('shape');
  if (TS_CLASSES[known]) { TS.console = known; if (!TS.shapePicked) TS.cls = known; }
  try {
    const r = await act('studio.view', {}, { quiet: true });
    if (r.map && Array.isArray(r.map.parts) && !TL.map) { TL.map = r.map; TL.stamp = r.stamp || Date.now(); }
  } catch (e) { return; }
  const s = tlScreen();
  if (!s) return;
  TS.console = s.cls;
  tsStore('shape', s.cls);
  if (!TS.shapePicked && TL.mode !== 'live') TS.cls = s.cls;
  if (TL.mode !== 'live') tsPaint();
}
function tsPickShape(c) { TS.cls = c; TS.shapePicked = true; tsPaint(); }

function tsZoom(d) {
  TS.zoom = d === 0 ? 1 : Math.max(0.5, Math.min(4, Math.round((TS.zoom || 1) * (d > 0 ? 1.25 : 0.8) * 100) / 100));
  if (Math.abs(TS.zoom - 1) < 0.06) TS.zoom = 1;
  tsPaint();
}
function tsWide(on) {
  tsStore('wide', on ? 'on' : null);
  document.body.classList.toggle('ts-wide', on);
  tsRepaint();
}

/* -------------------------------------------- several elements at once */

/* What is selected: TS.sel, with TS.multi around it when there is more. */
function tsSelIds() {
  if (!TS.sel) return [];
  return TS.multi.size > 1 && TS.multi.has(TS.sel) ? [...TS.multi] : [TS.sel];
}
function tsSelect(id, add) {
  if (!add) { TS.multi.clear(); TS.sel = id; return; }
  if (!TS.multi.has(TS.sel)) { TS.multi.clear(); if (TS.sel) TS.multi.add(TS.sel); }
  if (TS.multi.has(id)) TS.multi.delete(id); else TS.multi.add(id);
  TS.sel = TS.multi.has(id) ? id : [...TS.multi].pop() || null;
}

/* Locked elements let the pointer through; the layers still choose them.
 * A matter of this browser, not of the theme. */
const TS_LOCKS = new Set((tsStored('locks') || '').split('\n').filter(Boolean));
const tsLockKey = (id) => TS.id + '/' + TS.page + '/' + id;
const tsLocked = (id) => TS_LOCKS.has(tsLockKey(id));
function tsLock(ids, on) {
  for (const id of ids) if (on) TS_LOCKS.add(tsLockKey(id)); else TS_LOCKS.delete(tsLockKey(id));
  tsStore('locks', [...TS_LOCKS].slice(-400).join('\n'));
  tsRepaint();
}

/* Rectangles of several elements, one step of undo. */
function tsCommitRects(list) {
  const [W, H] = TS_CLASSES[TS.cls];
  tsEdit((o) => {
    for (const [id, r] of list) {
      const e0 = tsOwnEls(o, TS.page).find((x) => x.id === id);
      if (e0) tsSetGeometry(o, id, tsGeometry(tsMerged(o, e0, TS.cls), r, W, H));
    }
  });
}
function tsSelRects() {
  const o = tsVDoc();
  const [W, H] = TS_CLASSES[TS.cls];
  const els = tsScreen(o, TS.page).els;
  return tsSelIds().map((id) => els.find((e) => e.id === id)).filter(Boolean).map((e) => [e.id, tsRect(tsMerged(o, e, TS.cls), W, H)]);
}
function tsNudge(dx, dy) { tsCommitRects(tsSelRects().map(([id, r]) => [id, { ...r, x: r.x + dx, y: r.y + dy }])); }

/* One element lines up with the screen, several with each other. */
function tsAlign(how) {
  const list = tsSelRects();
  if (!list.length) return;
  const [W, H] = TS_CLASSES[TS.cls];
  const across = ['left', 'hcenter', 'right', 'hspace'].includes(how);
  const [p, s] = across ? ['x', 'w'] : ['y', 'h'];
  const a = list.length > 1 ? Math.min(...list.map(([, r]) => r[p])) : 0;
  const b = list.length > 1 ? Math.max(...list.map(([, r]) => r[p] + r[s])) : across ? W : H;
  if (how === 'hspace' || how === 'vspace') {
    if (list.length < 3) return;
    const by = [...list].sort((x, y) => x[1][p] - y[1][p]);
    const gap = (b - a - by.reduce((n, [, r]) => n + r[s], 0)) / (by.length - 1);
    let at = a;
    tsCommitRects(by.map(([id, r]) => { const n = [id, { ...r, [p]: at }]; at += r[s] + gap; return n; }));
    return;
  }
  const to = { left: () => a, top: () => a, right: (r) => b - r[s], bottom: (r) => b - r[s] }[how] || ((r) => (a + b - r[s]) / 2);
  tsCommitRects(list.map(([id, r]) => [id, { ...r, [p]: to(r) }]));
}
/* The bars and lines of each choice, in a 16 x 16 box. */
const TS_ALIGN = [
  ['left', 'M1 1V15M4 3H14V7H4ZM4 9H10V13H4Z'], ['hcenter', 'M8 1V15M3 3H13V7H3ZM5 9H11V13H5Z'], ['right', 'M15 1V15M2 3H12V7H2ZM6 9H12V13H6Z'],
  ['top', 'M1 1H15M3 4V14H7V4ZM9 4V10H13V4Z'], ['vcenter', 'M1 8H15M3 3V13H7V3ZM9 5V11H13V5Z'], ['bottom', 'M1 15H15M3 2V12H7V2ZM9 6V12H13V6Z'],
  ['hspace', 'M1 1V15M15 1V15M6 4H10V12H6Z'], ['vspace', 'M1 1H15M1 15H15M4 6V10H12V6Z'],
];
function tsAlignRow(n) {
  const ns = 'http://www.w3.org/2000/svg';
  const name = (k) => ({ left: T('tl_left'), right: T('tl_right'), top: C(1410, 'Top'), bottom: C(1412, 'Bottom'), hspace: T('ts_al_space'), vspace: T('ts_al_space') }[k] || C(1411, 'Center'));
  const glyph = (d) => {
    const svg = document.createElementNS(ns, 'svg');
    svg.setAttribute('viewBox', '0 0 16 16');
    svg.setAttribute('class', 'ts-aicon');
    const p = document.createElementNS(ns, 'path');
    p.setAttribute('d', d);
    svg.append(p);
    return svg;
  };
  return h('div', { class: 'ts-style' }, h('span', { text: T('ts_arrange') }),
    h('div', { class: 'ts-seg ts-align' }, ...TS_ALIGN.filter(([k]) => n > 2 || !/space/.test(k)).map(([k, d]) => h('button', {
      type: 'button', title: name(k), 'aria-label': name(k), data: { key: 'ts-arr-' + k }, on: { click: () => tsAlign(k) } }, glyph(d)))));
}

function tsMultiPanel(o) {
  const ids = tsSelIds();
  const locked = ids.every(tsLocked);
  return [
    h('div', { class: 'ts-elhead' }, h('h3', { text: T('ts_selected', ids.length) })),
    tsAlignRow(ids.length),
    h('div', { class: 'ts-row' },
      button(T('ts_duplicate'), () => tsDuplicate(), { icon: 'copy', key: 'ts-dup' }),
      button(T(locked ? 'ts_unlock' : 'ts_lock'), () => tsLock(ids, !locked), { icon: 'lock', key: 'ts-lock-all' }),
      button(C(618, 'Delete'), () => tsDelete(), { icon: 'trash-can', key: 'ts-del', cls: 'danger' })),
    h('p', { class: 'ts-hint', text: T('ts_multi_hint') })];
}

/* The clipboard: elements, also onto another scene or theme (there
 * without those that use this theme's own files). */
function tsCopy() {
  const els = tsScreen(tsVDoc(), TS.page).els.filter((e) => tsSelIds().includes(e.id));
  if (!els.length) return false;
  TS.clip = { theme: TS.id, page: TS.page, els: JSON.parse(JSON.stringify(els)) };
  return true;
}
function tsCanPaste(e, page) {
  if (TS.clip.theme !== TS.id && /"(img|fonts)\//.test(JSON.stringify(e))) return false;
  if (e.kind === 'list') return page === 'home' && (TS.clip.page === 'home');
  const k = TS_KINDS.find((x) => x.kind === e.kind && (x.bind || '') === (e.bind || '')) || TS_KINDS.find((x) => x.kind === e.kind);
  return !k || ((!k.page || k.page === page) && (!k.home || page === 'home'));
}
function tsPaste() {
  if (!TS.clip || !TS_LAYOUT_PAGES.has(TS.page)) return;
  const fit = TS.clip.els.filter((e) => tsCanPaste(e, TS.page));
  if (fit.length < TS.clip.els.length) toast(T('ts_paste_no'));
  if (fit.length) tsAddCopies(fit, TS.clip.page === TS.page && TS.clip.theme === TS.id ? 12 : 0);
}
function tsAddCopies(els, off) {
  tsEdit((x) => {
    const list = tsOwnEls(x, TS.page);
    TS.multi.clear();
    for (const e of els) {
      const c = JSON.parse(JSON.stringify(e));
      c.id = tsNewId(list, e.kind === 'list' ? e.bind || 'list' : e.kind);
      if (Array.isArray(c.template)) c.template.forEach((t, i) => { t.id = c.id + '-' + t.kind + '-' + (i + 1); });
      if (off && Array.isArray(c.pos)) c.pos = c.pos.map((v) => (typeof v === 'number' ? v + off : v));
      list.push(c);
      TS.multi.add(c.id);
      TS.sel = c.id;
    }
  });
}

/* Ctrl+C, X, V, D and A on a scene's canvas, wherever the focus is but
 * in a field; the page's text selection keeps its own copy. */
function tsKeys(ev) {
  if (TS.play) return;
  if (!(ev.ctrlKey || ev.metaKey) || ev.altKey || ev.shiftKey || !TS.root || !TS.root.isConnected || modalClose || TS_CARD.full) return;
  if (TL.mode === 'live' || tsSceneOf(TS.scene).kind !== 'layout' || typing(ev.target)) return;
  const k = ev.key.toLowerCase();
  if ((k === 'c' || k === 'x') && String(window.getSelection() || '')) return;
  const done = { c: () => tsCopy(), x: () => { if (tsCopy()) tsDelete(); }, v: () => tsPaste(), d: () => { if (TS.sel) tsDuplicate(); },
    a: () => { const els = tsScreen(tsVDoc(), TS.page).els.filter((e) => !tsLocked(e.id)); TS.multi = new Set(els.map((e) => e.id)); TS.sel = els.length ? els[0].id : null; tsPaint(); } }[k];
  if (!done) return;
  ev.preventDefault();
  done();
}
document.addEventListener('keydown', tsKeys);

/* --------------------------------------------------- the short panel */

/* The options most themes never touch go under "Advanced", closed until
 * it is opened once (then it stays open). */
const tsAdv = (n) => { if (n && n.dataset) n.dataset.adv = '1'; return n; };
function tsFold(nodes) {
  const all = nodes.filter(Boolean);
  const adv = all.filter((n) => n.dataset && n.dataset.adv);
  if (adv.length < 2) return all;
  const d = h('details', { class: 'ts-adv', data: { key: 'ts-adv' } }, h('summary', { text: T('ts_advanced') }), ...adv);
  d.open = tsStored('advanced') === 'on';
  d.addEventListener('toggle', () => tsStore('advanced', d.open ? 'on' : null));
  return [...all.filter((n) => !adv.includes(n)), d];
}

/* ------------------------------------------------ details and versions */

/* What nuubos-themectl answered, in the user's words. */
function themeWhy(lines) {
  const e = list(lines).find((l) => /^ERR /.test(l)) || '';
  const [, code, arg] = e.split(' ');
  if (code === 'base') return T('te_e_base', arg || '');
  if (code === 'incompatible') return T('te_e_new');
  if (code === 'full') return T('te_e_full');
  if (['archive', 'manifest', 'size', 'format', 'id', 'builtin', 'source'].includes(code)) return T('te_e_file');
  return e.slice(4);
}

function tsInfoFields(o, version) {
  return [{ name: 'name', label: C(1146, 'Name'), value: o.name || '' }, { name: 'author', label: T('te_author'), value: o.author || '' },
    { name: 'version', label: C(485, 'Version'), value: version || o.version || '1.0' }];
}
function tsSetInfo(v) {
  const clean = (s, n) => String(s || '').replace(/[\u0000-\u001f]+/g, ' ').trim().slice(0, n);
  const version = clean(v.version, 16).replace(/[^0-9.]/g, '').replace(/^\.+|\.+$/g, '').replace(/\.{2,}/g, '.');
  tsEdit((x) => {
    const name = clean(v.name, 40) || x.name;
    const m = teMood(x);
    if (m.name === x.name) m.name = name;
    x.name = name;
    x.author = clean(v.author, 40) || x.author;
    x.version = version || x.version || '1.0';
  });
}
async function tsInfo() {
  const v = await form(C(523, 'Details'), tsInfoFields(tsDoc()));
  if (v) { tsSetInfo(v); refresh(); }
}

/* The next version after one that was already exported: 1.0 -> 1.1. */
function tsNextVersion(v) {
  const p = String(v || '1.0').split('.');
  if (p.length < 2) p.push('0');
  p[p.length - 1] = String((Number(p[p.length - 1]) || 0) + 1);
  return p.join('.');
}

/* Export: the console packs the whole theme into one .nuubtheme file. */
async function tsExport() {
  const o = tsDoc();
  const was = tsStored('exported.' + TE.id);
  const v = await form(T('te_export'), tsInfoFields(o, was && was === o.version ? tsNextVersion(o.version) : o.version), { text: T('te_export_hint'), ok: T('te_export') });
  if (!v) return;
  tsSetInfo(v);
  if (!(await teFlush())) { toast(T('te_failed'), TE.lines.join(' · '), true); return; }
  const r = await act('theme.export', { id: TE.id });
  if (!r.ok || !r.path) { toast(T('te_failed'), themeWhy(r.lines), true); return; }
  tsStore('exported.' + TE.id, tsDoc().version || '');
  const a = h('a', { href: '/api/download?' + new URLSearchParams({ p: r.path }), download: r.path.split('/').pop() });
  document.body.append(a);
  a.click();
  a.remove();
}

/* The versions of the theme on view: one saved by hand, those the console
 * keeps by itself while it is edited; restoring keeps the present one. */
function tsVersions() {
  const body = h('div', { class: 'opts ts-vers' });
  const box = h('div', { class: 'sheet', role: 'dialog', 'aria-label': T('ts_versions') }, h('h3', { text: T('ts_versions') }),
    h('p', { class: 'ts-hint', text: T('ts_ver_hint') }));
  const name = h('input', { class: 'input', type: 'text', placeholder: C(1146, 'Name'), 'aria-label': C(1146, 'Name'), maxlength: '60', data: { key: 'ts-ver-name' } });
  const small = (label, ic, key, fn) => {
    const b = h('button', { type: 'button', class: 'btn', data: { key } }, icon(ic), label);
    b.addEventListener('click', async () => { b.disabled = true; try { await fn(); } catch (e) { /* reported */ } b.disabled = false; });
    return b;
  };
  const load = async () => {
    const l = rows((await get('theme_versions', { id: TE.id }, true)).version);
    body.replaceChildren(...(l.length ? l.map(([t, kind, text]) => h('div', { class: 'row ts-ver', data: { key: 'ts-ver-' + t } },
      h('span', { class: 'rt' }, h('span', { class: 'title', text: kind === 'named' && text ? text : C(765, 'Automatic Save') }), h('span', { class: 'detail', text: dateText(Number(t)) })),
      small(C(635, 'Restore'), 'rotate-left', 'ts-ver-r-' + t, () => restore(t)),
      small(C(618, 'Delete'), 'trash-can', 'ts-ver-d-' + t, async () => { await act('theme.version_remove', { id: TE.id, stamp: t }); await load(); })))
      : []));
  };
  const save = async () => {
    await teFlush();
    const r = await act('theme.version_save', { id: TE.id, name: name.value.trim() || (tsDoc().name + ' ' + (tsDoc().version || '')).trim() });
    if (!r.ok) { toast(T('te_failed'), themeWhy(r.lines), true); return; }
    name.value = '';
    await load();
  };
  const restore = async (t) => {
    await teFlush();
    const before = TE.json;
    const r = await act('theme.version_restore', { id: TE.id, stamp: t });
    if (!r.ok) { toast(T('te_failed'), themeWhy(r.lines), true); return; }
    const src = await get('theme_source', { id: TE.id, open: '1' }, true);
    TS.undo.push(before);
    TS.redo = [];
    Object.assign(TE, { json: src.json, ok: true, lines: [] });
    tsSelect(null);
    modalClose(null);
    tsRepaint();
    tsPaintStatus();
  };
  name.addEventListener('keydown', (ev) => { if (ev.key === 'Enter') { ev.preventDefault(); save().catch(() => {}); } });
  box.append(h('div', { class: 'ts-ver-new' }, name, small(T('ts_ver_save'), 'plus', 'ts-ver-save', save)), body);
  openModal(box, () => {});
  load().catch(() => {});
  name.focus();
}

/* ------------------------------------------------ import, a new theme */

/* A .nuubtheme goes into the console's inbox folder, then is installed. */
async function themeImport(file) {
  const name = (file.name.replace(/\.(nuubtheme|zip)$/i, '').replace(/[^A-Za-z0-9._-]+/g, '-').replace(/^[.-]+/, '').slice(0, 80) || 'theme') + '.nuubtheme';
  try {
    await upload(THEMES_INBOX, file, { name, replace: true, mkdirs: true });
  } catch (e) { toast(T('upload_failed', file.name), reason(e.code), true); return; }
  await themeInstall(name);
}
async function themeInstall(name) {
  let r = await act('theme.import', { file: name });
  const older = list(r.lines).map((l) => /^ERR older (.*)$/.exec(l)).find(Boolean);
  if (older) {
    const v = await form(T('te_import'), [], { text: T('te_older', older[1]), ok: T('tl_replace') });
    if (!v) return;
    r = await act('theme.import', { file: name, force: '1' });
  }
  const id = (/^OK (.*)$/.exec(list(r.lines).find((l) => /^OK /.test(l)) || '') || [])[1];
  if (!r.ok || !id) { toast(T('te_failed'), themeWhy(r.lines), true); forget('theme_inbox'); refresh(); return; }
  if (TE.id === id) TE.id = null;
  for (const t of ['themes', 'theme_source', 'theme_inbox']) forget(t);
  const t = rows((await get('themes', {}, true)).list).find((x) => x[0] === id);
  toast(T('te_imported', t ? t[1] : id));
  refresh();
}
function themeImportPick() {
  const input = h('input', { type: 'file', accept: '.nuubtheme,.zip' });
  input.addEventListener('change', () => { if (input.files[0]) themeImport(input.files[0]).catch(() => {}); });
  input.click();
}
/* Files someone dropped into the folder themselves. */
function themeInboxRows(l) {
  if (!l.length) return [];
  return [section(T('te_inbox')), group(...l.map(([file, , name, version, state]) => h('div', { class: 'row ts-ver', data: { key: 'ti-' + file } },
    h('span', { class: 'rt' }, h('span', { class: 'title', text: name || file }), h('span', { class: 'detail', text: state === 'OK' ? C(485, 'Version') + ' ' + version : themeWhy([state]) })),
    state === 'OK' ? button(T('te_install'), () => themeInstall(file), { icon: 'download', key: 'ti-in-' + file, cls: 'primary' }) : null,
    button(C(618, 'Delete'), async () => { await act('files.delete', { path: THEMES_INBOX + '/' + file }); forget('theme_inbox'); }, { icon: 'trash-can', key: 'ti-del-' + file }))))];
}

/* A new theme in one sheet: its name, where it starts from, a palette
 * (the moods of nuubOS's own themes) and a font; refined in the Studio. */
async function themeWizard(themes, picture, create) {
  const st = { base: 'nuubos', mood: '', font: '' };
  const src = {};
  await Promise.all(themes.map(async (t) => { try { src[t[0]] = JSON.parse((await get('theme_source', { id: t[0] })).json); } catch (e) { /* left out */ } }));
  /* A theme that is only colours is a palette, not another start. */
  themes = themes.filter((t) => { const j = src[t[0]]; return !j || t[0] === 'nuubos' || j.screens || j.components; });
  const std = Object.values((src.nuubos || {}).moods || {})[0] || { colors: {} };
  const moods = Object.entries(src).flatMap(([id, j]) => Object.entries(j.moods || {}).map(([k, m]) => ({ key: id + '/' + k, name: m.name || j.name, colors: { ...std.colors, ...m.colors } })))
    .filter((m) => m.colors.background && m.colors.accent);
  const name = h('input', { class: 'input', type: 'text', maxlength: '40', placeholder: T('te_new'), 'aria-label': C(1146, 'Name'), data: { key: 'tw-name' } });
  const pick = (key, value, on, ...kids) => h('button', { type: 'button', class: 'tw-pick' + (on ? ' on' : ''), data: { key: 'tw-' + key + '-' + value }, 'aria-pressed': on ? 'true' : 'false',
    on: { click: () => { st[key] = value; paint(); } } }, ...kids);
  const box = h('div', { class: 'tw-steps' });
  const fonts = TS_FONTS.filter(([g]) => g !== 'plain').flatMap(([, l]) => l.slice(0, 2));
  const pics = new Map(themes.map((t) => [t[0], picture(t)]));
  function paint() {
    const top = box.scrollTop;
    box.replaceChildren(
      h('h3', { text: T('te_from') }),
      h('div', { class: 'tw-row' }, ...themes.map((t) => pick('base', t[0], st.base === t[0], h('span', { class: 'tw-pic' }, pics.get(t[0])), h('span', { text: t[1] }))),
        pick('base', '', st.base === '', h('span', { class: 'tw-pic' }, icon('plus')), h('span', { text: T('te_scratch') }))),
      h('h3', { text: T('te_colors') }),
      h('div', { class: 'tw-row' }, pick('mood', '', st.mood === '', h('span', { text: T('te_as_base') })),
        ...moods.map((m) => pick('mood', m.key, st.mood === m.key, h('span', { class: 'tw-pal' }, ...['background', 'surface', 'accent', 'text'].map((c) => h('i', { style: `background:${m.colors[c]}` }))), h('span', { text: m.name })))),
      h('h3', { text: T('tl_font') }),
      h('div', { class: 'tw-row' }, pick('font', '', st.font === '', h('span', { text: T('te_as_base') })),
        ...fonts.map(([f, n]) => pick('font', f, st.font === f, h('span', { class: 'tw-font', style: tsFace(tsFontSrc(f)), text: n })))));
    box.scrollTop = top;
  }
  paint();
  return new Promise((resolve) => {
    const go1 = async (ev) => {
      ev.preventDefault();
      const ok = f.querySelector('[data-key="tw-ok"]');
      ok.disabled = true;
      const mood = moods.find((m) => m.key === st.mood);
      try { await create({ name: name.value.trim() || T('te_new'), base: st.base, colors: mood ? mood.colors : null, font: st.font }); } catch (e) { ok.disabled = false; return; }
      if (modalClose) modalClose(true);
    };
    const f = h('form', { class: 'dialog tw', role: 'dialog', 'aria-label': T('te_new'), on: { submit: go1 } },
      h('h3', { text: T('te_new') }), h('div', { class: 'field' }, name), box,
      h('div', { class: 'actions' }, h('button', { class: 'btn', type: 'button', text: C(619, 'Cancel'), on: { click: () => modalClose(null) } }),
        h('button', { class: 'btn primary', type: 'submit', text: T('te_create'), data: { key: 'tw-ok' } })));
    openModal(f, resolve);
    name.focus();
  });
}
