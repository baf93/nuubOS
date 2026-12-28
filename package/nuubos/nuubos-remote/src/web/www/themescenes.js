'use strict';
/* Theme Studio by scenes (docs/dev/theming.md "Studio scenes"; the user
 * 2026-12-23: buttons that open each scene, its canvas, ready-made
 * elements of today's Home in their modes and fully custom ones dragged
 * into it). Layout scenes (Home, a system's games, Game Details, Start
 * Game) open already made of elements: nuubOS's look taken apart
 * (tsDecompose), copied into the theme at the first change. Style scenes
 * (Settings, Quick Menu, notifications, volume, keyboard, login, app
 * page) are drawn here from the theme's components: a click on a part
 * opens its style. "Overall Style" holds colours, fonts, corners, motion,
 * sounds and the components every scene shares. The console's own screen
 * stays one click away ("Try on the Console", themelive.js). */

const TS_SCENES = [
  { id: 'home', kind: 'layout', label: () => T('ts_page_home'),
    parts: ['background', 'top_bar', 'bottom_bar', 'game_card', 'focus', 'section_title'] },
  { id: 'game_list', kind: 'layout', label: () => T('ts_page_games'),
    parts: ['background', 'top_bar', 'bottom_bar', 'game_card', 'focus', 'panel'] },
  { id: 'game_details', kind: 'layout', label: () => C(522, 'Game Details'),
    parts: ['background', 'button', 'chip', 'focus'] },
  { id: 'start_game', kind: 'layout', label: () => T('ts_page_start'), parts: ['background', 'popup', 'focus'] },
  { id: 'settings', kind: 'style', label: () => T('tl_k_settings'),
    parts: ['settings_menu', 'page_title', 'section_title', 'list_row', 'chevron', 'toggle', 'slider', 'button', 'popup', 'focus'] },
  { id: 'quick_menu', kind: 'style', label: () => T('tl_p_quick_menu'),
    parts: ['quick_menu', 'section_title', 'list_row', 'toggle', 'slider', 'popup', 'focus'] },
  { id: 'toast', kind: 'style', label: () => T('tl_p_toast'), parts: ['toast'] },
  { id: 'osd', kind: 'style', label: () => T('tl_p_osd'), parts: ['osd'] },
  { id: 'keyboard', kind: 'style', label: () => T('tl_p_keyboard'), parts: ['keyboard'] },
  { id: 'login', kind: 'style', label: () => T('tl_p_user_picker'), parts: ['user_picker', 'background'] },
  { id: 'app_page', kind: 'style', label: () => T('tl_p_app_page'), parts: ['app_page', 'page_title', 'list_row', 'button'] },
  { id: 'style', kind: 'general', label: () => T('ts_sc_style'),
    parts: ['theme', 'background', 'game_card', 'focus', 'top_bar', 'bottom_bar', 'section_title'] },
];
const tsSceneOf = (id) => TS_SCENES.find((s) => s.id === id) || TS_SCENES[0];
const TS_LAYOUT_PAGES = new Set(TS_SCENES.filter((s) => s.kind === 'layout').map((s) => s.id));

/* The sections of today's Home, each in its modes (the ready-made
 * lists), and the size a new one takes (u at 640x480). */
const TS_SECTIONS = [['recent', 'tl_r_recent', 'clock'], ['systems', 'tl_r_systems', 'gamepad'],
  ['collections', 'tl_r_collections', 'star'], ['apps', 'tl_r_apps', 'layer-group']];
const TS_LIST_SIZES = {
  carousel: ['100%', 170], grid: [300, 260], list: [260, 300], wheel: [260, 360], hero: ['100%', 260], shelf: ['100%', 160],
};
const TS_CUSTOM = ['text', 'image', 'rect'];

/* The document drawn on the canvas: a layout scene nobody changed yet is
 * shown taken apart, exactly as the first change will store it. */
function tsVDoc() {
  const o = TS.peek ? JSON.parse(TS.peek) : tsDoc();
  if (!TS_LAYOUT_PAGES.has(TS.page)) return o;
  if (tsScreen(o, TS.page).els.some(tsEssential)) return o;
  const c = JSON.parse(JSON.stringify(o));
  tsOwnEls(c, TS.page);
  return c;
}

/* nuubOS's look of a page as elements: the bar items and hints
 * (tsCustomizeDoc), Home's rows as one list per section, Game Details
 * as its parts. */
function tsDecompose(o, page) {
  tsCustomizeDoc(o, page);
  const els = o.screens[page].elements;
  if (page === 'home') tsSplitRows(els);
  if (page === 'game_details') tsSplitDetails(els);
}

function tsRepaint() {
  if (TL.mode === 'live') tlPaint(); else tsPaint();
}

/* ------------------------------------------------------- the library */

/* A library entry dropped (or clicked) on the canvas; at = canvas point
 * in screen pixels of the shape on view. */
function tsDrop(item, at) {
  TL.part = null;
  if (item.section) { tsAddSection(item.section, item.layout || 'carousel', at); return; }
  if (item.mode) { tsSetListMode(item.mode); return; }
  tsAdd(item.entry, at);
}

function tsAddSection(bind, layout, at) {
  tsEdit((o) => {
    const els = tsOwnEls(o, 'home');
    const id = tsNewId(els, bind);
    const e = { id, kind: 'list', bind, layout, pos: [24, 120], size: TS_LIST_SIZES[layout] || [300, 180] };
    tsPlace(e, at);
    els.push(e);
    TS.sel = id;
  });
}

/* A system's games: the mode of its one list. */
function tsSetListMode(layout) {
  tsEdit((o) => {
    const els = tsOwnEls(o, TS.page);
    const e = els.find(tsEssential);
    if (!e || e.kind !== 'list') return;
    if (layout === 'grid') delete e.layout; else e.layout = layout;
    TS.sel = e.id;
  });
}

/* An element centred on the point it was dropped at. */
function tsPlace(e, at) {
  if (!at) return;
  const [W, H] = TS_CLASSES[TS.cls];
  const u = H / 480;
  const w = tsLen(e.size[0], W, u), hh = tsLen(e.size[1], H, u);
  const x = Math.max(0, Math.min(W - w, at.x - w / 2)), y = Math.max(0, Math.min(H - hh, at.y - hh / 2));
  e.pos = [typeof e.size[0] === 'string' && e.size[0] === '100%' ? 0 : Math.round(x / u), Math.round(y / u)];
}

function tsLibTile(item, label, ic, extra) {
  const tile = h('div', {
    class: 'ts-pre', draggable: 'true', role: 'button', tabindex: '0', title: T('ts_drag_hint'), data: { key: 'ts-pre-' + item.key },
    on: {
      click: (ev) => { if (!ev.target.closest('.ts-pre-modes')) tsDrop(item); },
      keydown: (ev) => { if (ev.key === 'Enter') tsDrop(item); },
      dragstart: (ev) => { TS.dragItem = item; ev.dataTransfer.setData('text/plain', item.key); ev.dataTransfer.effectAllowed = 'copy'; },
      dragend: () => { TS.dragItem = null; },
    },
  }, h('div', { class: 'ts-pre-head' }, item.entry && item.entry.shape ? tsShapeSvg(item.entry.shape) : icon(ic), h('span', { text: label })), extra || null);
  return tile;
}

function tsModes(item, cur) {
  return h('div', { class: 'ts-pre-modes' }, ...TS_LAYOUTS.map(([v, key]) => h('button', {
    type: 'button', class: cur === v ? 'on' : '', text: T(key), data: { key: 'ts-pre-' + item.key + '-' + v },
    on: { click: () => tsDrop({ ...item, layout: v, mode: item.mode ? v : undefined }) },
  })));
}

function tsLibrary(o, free) {
  const page = TS.page;
  const nodes = [h('h3', { text: T('ts_ready') })];
  const tiles = [];
  if (page === 'home') {
    for (const [bind, key, ic] of TS_SECTIONS) {
      const item = { key: 'sec-' + bind, section: bind, layout: 'carousel' };
      tiles.push(tsLibTile(item, T(key), ic, tsModes(item)));
    }
  } else if (page === 'game_list') {
    const list = tsScreen(o, page).els.find((e) => e.kind === 'list');
    const item = { key: 'mode', mode: 'grid' };
    if (list) tiles.push(tsLibTile(item, tsListName(list), 'gamepad', tsModes(item, list.layout || 'grid')));
  }
  /* The battery's percentage is one of its Show choices, not a piece. */
  const pieces = TS_KINDS.filter((x) => (!TS_CUSTOM.includes(x.kind) || x.bind) && x.kind !== 'list' && x.kind !== 'battery_percent' && (!x.page || x.page === page)
    && !(page !== 'game_details' && x.page === 'game_details'));
  nodes.push(h('p', { class: 'ts-hint', text: T(page === 'home' ? 'ts_ready_hint' : 'ts_parts_hint') }),
    h('div', { class: 'ts-pres' }, ...tiles),
    h('div', { class: 'ts-add' }, ...pieces.map((x) => tsLibTile({ key: x.key || x.kind, entry: x }, x.label(), x.icon))));
  nodes.push(h('h3', { text: T('ts_custom') }),
    h('div', { class: 'ts-add' }, ...TS_KINDS.filter((x) => TS_CUSTOM.includes(x.kind) && !x.bind).map((x) => tsLibTile({ key: x.key || x.kind, entry: x }, x.label(), x.icon))),
    h('p', { class: 'ts-hint', text: T('ts_drag_hint') }));
  return nodes;
}

/* The parts of a scene whose style is set here (left of a style scene,
 * right of a layout scene with nothing selected). */
/* Home's section titles are nuubOS's rows' titles: a Home without those
 * rows has none to style (Settings and the Quick Menu still do). */
function tsScenePartsNow(sc) {
  if (sc.id !== 'home' && sc.id !== 'style') return sc.parts;
  const saved = TS.page;
  TS.page = 'home';
  const els = tsScreen(tsVDoc(), 'home').els;
  TS.page = saved;
  const rows = !els.some(tsEssential) || els.some((e) => e.kind === 'list' && (e.bind || 'rows') === 'rows');
  return sc.parts.filter((p) => p !== 'section_title' || rows);
}
function tsPartList(sc) {
  return h('div', { class: 'ts-layers' }, ...tsScenePartsNow(sc).map((p) => h('div', {
    class: 'ts-layer' + (TL.part === p || (p === 'theme' && !TL.part) ? ' on' : ''), data: { key: 'ts-part-' + p },
    on: { click: () => { TL.part = p === 'theme' ? null : p; TL.idx = -1; TS.sel = null; tsPaint(); } },
  }, icon(p === 'theme' ? 'palette' : 'sliders'), h('span', { text: p === 'theme' ? T('ts_sc_theme') : tlPartName(p) }))));
}

function tsScenePanel(o, sc) {
  const nodes = [h('h3', { text: sc.label() }), h('p', { class: 'ts-hint', text: T('ts_scene_hint') }),
    h('h3', { text: T('ts_scene_parts') }), tsPartList(sc)];
  /* Only once the scene was changed (the canvas shows it taken apart
   * before that). */
  const real = tsDoc();
  const scr = real.screens && real.screens[TS.page];
  if (scr && Array.isArray(scr.elements)) {
    nodes.push(button(T('ts_scene_reset'), () => tsEdit((x) => {
      const ids = new Set(x.screens[TS.page].elements.map((e) => e.id));
      delete x.screens[TS.page].elements;
      delete x.screens[TS.page].bars;
      for (const c of Object.keys(x.overrides || {})) for (const id of ids) if (x.overrides[c]) delete x.overrides[c][id];
      TS.sel = null;
    }), { icon: 'rotate-left', key: 'ts-scene-reset', arm: { prompt: T('ts_scene_reset_sure') } }));
  }
  return nodes;
}

/* ---------------------------------------------------- style scenes */

function tsCornerPx(v, o, def) {
  if (v === undefined || v === '') return def;
  if (typeof v === 'number') return v;
  const c = { ...(((TS.base && TS.base.shape) || {}).corners || {}), ...(((o.shape || {}).corners) || {}) };
  return c[v] !== undefined ? Number(c[v]) : def;
}

/* One clickable part of the mock: x, y, w, h in 640x480 pixels. */
function tsMp(part, r, style, ...kids) {
  const k = TS.mk;
  const base = r ? `left:${r[0] * k}px;top:${r[1] * k}px;width:${r[2] * k}px;height:${r[3] * k}px;` : '';
  return h('div', { class: 'ts-mp' + (part && TL.part === part ? ' on' : ''), data: part ? { part, key: 'ts-mp-' + part } : {}, style: base + (style || '') }, ...kids);
}
function tsTxt(text, size, color, weight, extra) {
  return h('span', { class: 'ts-mt', text, style: `font-size:${size * TS.mk}px;color:${color};font-weight:${weight || 400};${extra || ''}` });
}

/* The theme's title font has no web copy here: a serif stands in for it. */
/* A text's font on the canvas as the console draws it: a font file of
 * the theme (fonts/x.ttf: loaded from the theme folder, the canvas drawn
 * again once it is there), the theme's title / UI font, else the page's. */
const TS_FACES = new Map();
function tsFace(path) {
  const fam = 'tsf-' + path.replace(/[^A-Za-z0-9]+/g, '-');
  if (!TS_FACES.has(path)) {
    TS_FACES.set(path, 'loading');
    const url = path.startsWith('/') ? path : THEMES_EDIT + '/' + TS.id + '/' + path;
    try {
      const f = new FontFace(fam, `url("/api/download?${new URLSearchParams({ p: url })}")`);
      f.load().then((x) => { document.fonts.add(x); TS_FACES.set(path, 'ok'); tsRepaint(); }, () => TS_FACES.set(path, 'bad'));
    } catch (e) { TS_FACES.set(path, 'bad'); }
  }
  return `font-family:'${fam}',sans-serif;`;
}
function tsFam(font) {
  const fonts = { ...((TS.base && TS.base.fonts) || {}), ...((tsDoc() || {}).fonts || {}) };
  const own = (o) => ((tsDoc() || {}).fonts || {})[o];
  if (font && font !== 'ui' && font !== 'title') return tsFace(font);
  if (font === 'title') return own('title') ? tsFace(own('title')) : fonts.title ? 'font-family:Georgia,serif;' : own('ui') ? tsFace(own('ui')) : '';
  return own('ui') ? tsFace(own('ui')) : '';
}

function tsMockRow(o, colors, r, label, focused, right, onPanel) {
  const k = TS.mk;
  const row = tlComp(o, 'list_row').cur;
  const foc = tlComp(o, 'focus').cur;
  const v = row.variant || 'card';
  const rad = v === 'pill' ? r[3] / 2 : v === 'flat' ? 0 : tsCornerPx(row.radius, o, 12);
  /* On the Quick Menu's panel nuubOS's rows are a step lighter. */
  const plain = onPanel ? `color-mix(in srgb, ${colors.surface} 86%, #fff)` : colors.surface;
  const fill = focused ? (tsColor(row.focus_fill, colors) || colors['focus-fill']) : v === 'flat' ? 'transparent' : (tsColor(row.fill, colors) || plain);
  const ink = focused ? (tsColor(row.focus_text, colors) || colors.text) : (tsColor(row.text, colors) || colors.text);
  const bw = Number(row.border_w) || 0;
  const fw = Number(foc.width) || 3;
  const fc = tsColor(foc.color, colors) || colors['accent-light'] || colors.accent;
  /* A ring sits outside the row, a border inside it. */
  const ring = focused ? (foc.variant === 'border' ? `box-shadow:inset 0 0 0 ${fw * k}px ${fc};` : `box-shadow:0 0 0 ${fw * k}px ${fc};`) : '';
  const sep = tsColor(row.separator, colors);
  const words = h('span', { style: 'display:flex;flex-direction:column;min-width:0' },
    tsTxt(row.uppercase ? label.toUpperCase() : label, Number(row.size) || 17, ink, Number(row.weight) || 400, tsFam(row.font)),
    right !== undefined ? null : tsTxt(T('tl_detail_ink'), 12, tsColor(row.detail, colors) || colors['text-secondary'], 400, tsFam(row.font)));
  const val = right !== undefined ? null : tsTxt(T('tl_value_ink'), 14, tsColor(row.value, colors) || colors['text-secondary'], 500, tsFam(row.font));
  return tsMp('list_row', r, `background:${fill};border-radius:${rad * k}px;padding:0 ${14 * k}px;justify-content:space-between;`
    + (bw ? `border:${bw * k}px solid ${tsColor(row.border, colors) || colors.accent};` : '') + ring
    + (sep ? `border-bottom:${Math.max(1, bw) * k}px solid ${sep};` : ''),
  words, right || val);
}

function tsMockChevron(o, colors) {
  const c = tlComp(o, 'chevron').cur;
  const glyph = { triangle: '▸', plus: '+', none: '' }[c.variant] ?? '›';
  return tsMp('chevron', null, 'position:static;', tsTxt(glyph, Number(c.size) || 22, tsColor(c.color, colors) || colors['text-secondary'], 700));
}

/* Mirrors the console's toggle: a switch, a square switch, a checkbox or a
 * radio, with the knob sizes, outline, mark and shadow the theme sets. */
function tsMockToggle(o, colors, on) {
  const k = TS.mk;
  const t = tlComp(o, 'toggle').cur;
  const v = t.variant || 'switch';
  const box = v === 'checkbox' || v === 'radio';
  const hh = Number(t.height) || 24;
  const w = box ? hh : (Number(t.width) || 44);
  const accent = tsColor(t.color, colors) || colors.accent;
  const track = on ? accent : (tsColor(t.off, colors) || colors['accent-muted'] || '#3a3f47');
  const knob = on ? (tsColor(t.knob, colors) || '#fff') : (tsColor(t.knob_off, colors) || colors['text-secondary']);
  const bw = t.border_w === undefined ? (box ? 2 : 0) : Number(t.border_w);
  const bc = tsColor(t.border, colors) || (box ? colors['text-secondary'] : accent);
  const outline = bw && (!on || box) ? `box-shadow:inset 0 0 0 ${bw * k}px ${bc};` : '';
  const shadow = Number(t.shadow) ? `box-shadow:0 ${Number(t.shadow) / 2 * k}px ${Number(t.shadow) * k}px rgba(0,0,0,.45);` : '';
  const rad = v === 'radio' ? hh / 2 : v === 'checkbox' ? 4 : v === 'square' ? 4 : hh / 2;
  const kids = [];
  if (box) {
    if (on) {
      const mark = t.icon === 'dot' || (v === 'radio' && t.icon !== 'check') ? 'dot' : 'check';
      kids.push(mark === 'dot'
        ? h('i', { style: `position:absolute;left:50%;top:50%;width:${hh * .42 * k}px;height:${hh * .42 * k}px;margin:${-hh * .21 * k}px;border-radius:50%;background:${knob};${shadow}` })
        : h('i', { class: 'ts-tick', style: `position:absolute;inset:${hh * .18 * k}px;color:${knob}`, text: '✓' }));
    }
  } else {
    const ks = Math.min(hh, on ? (Number(t.knob_size) || 18) : (Number(t.knob_off_size) || Number(t.knob_size) || 18));
    const pad = (hh - ks) / 2;
    const kr = v === 'square' ? Math.min(3, ks / 2) : ks / 2;
    kids.push(h('i', { style: `position:absolute;top:${pad * k}px;${on ? 'right' : 'left'}:${Math.max(pad, 2) * k}px;width:${ks * k}px;height:${ks * k}px;border-radius:${kr * k}px;background:${knob};${shadow}` },
      on && t.icon === 'check' ? h('b', { class: 'ts-tick', style: `color:${accent}`, text: '✓' }) : null,
      on && t.icon === 'dot' ? h('b', { style: `position:absolute;left:35%;top:35%;width:30%;height:30%;border-radius:50%;background:${accent}` }) : null));
  }
  return tsMp('toggle', null, `position:relative;flex:none;width:${w * k}px;height:${hh * k}px;border-radius:${rad * k}px;background:${box && !on ? 'transparent' : track};${outline}`, ...kids);
}

function tsMockSlider(o, colors, r) {
  const k = TS.mk;
  const s = tlComp(o, 'slider').cur;
  const th = Number(s.thickness) || (s.variant === 'thin' ? 2 : 4);
  const fill = tsColor(s.color, colors) || colors.accent;
  const track = tsColor(s.track, colors) || colors['accent-muted'] || '#3a3f47';
  const knob = tsColor(s.knob, colors) || '#fff';
  const shape = s.knob_shape || 'round';
  const ks = Number(s.knob_size) || 16;
  const kw = shape === 'bar' ? Math.max(4, ks * .4) : ks, kh = ks;
  const tr = s.radius === undefined ? th : Number(s.radius);
  const kb = Number(s.knob_border_w) ? `box-shadow:inset 0 0 0 ${Number(s.knob_border_w) * k}px ${tsColor(s.knob_border, colors) || fill};` : '';
  return tsMp('slider', r, '',
    h('i', { style: `position:absolute;left:0;right:0;top:${(r[3] - th) / 2 * k}px;height:${th * k}px;border-radius:${tr * k}px;background:${track}` }),
    h('i', { style: `position:absolute;left:0;width:64%;top:${(r[3] - th) / 2 * k}px;height:${th * k}px;border-radius:${tr * k}px;background:${fill}` }),
    shape === 'none' ? null : h('i', { style: `position:absolute;left:calc(64% - ${kw / 2 * k}px);top:${(r[3] - kh) / 2 * k}px;width:${kw * k}px;height:${kh * k}px;border-radius:${(shape === 'round' ? kh / 2 : 3) * k}px;background:${knob};${kb}` }));
}

function tsMockSection(o, colors, r, text) {
  const k = TS.mk;
  const s = tlComp(o, 'section_title').cur;
  const fill = tsColor(s.fill, colors);
  const ink = tsColor(s.color, colors) || colors.accent;
  const dc = tsColor(s.decoration_color, colors) || ink;
  const ls = Number(s.letter_spacing) ? `letter-spacing:${Number(s.letter_spacing) * k}px;` : '';
  const word = tsTxt(s.uppercase ? text.toUpperCase() : text, Number(s.size) || 13, ink, Number(s.weight) || 700,
    tsFam(s.font) + ls + (s.decoration === 'underline' ? `text-decoration:underline;text-decoration-color:${dc};text-underline-offset:${3 * k}px;` : ''));
  return tsMp('section_title', r, (fill ? `background:${fill};border-radius:${4 * k}px;padding:0 ${6 * k}px;` : '') + `gap:${8 * k}px;`,
    word, s.decoration === 'line' ? h('i', { style: `flex:1;height:${Math.max(1, k)}px;background:${dc}` }) : null);
}

function tsMockButton(o, colors, r, text, focused) {
  const k = TS.mk;
  const b = tlComp(o, 'button').cur;
  const rad = b.radius === undefined ? r[3] / 2 : tsCornerPx(b.radius, o, r[3] / 2);
  const fill = focused ? (tsColor(b.focus_fill, colors) || colors.accent) : (tsColor(b.fill, colors) || colors.surface);
  const ink = focused ? (tsColor(b.focus_text, colors) || colors['accent-text'] || '#000') : (tsColor(b.text, colors) || colors.text);
  const bw = Number(b.border_w) || 0;
  const sh = Number(b.shadow) || 0;
  return tsMp('button', r, `justify-content:center;background:${fill};border-radius:${rad * k}px;` + (bw ? `border:${bw * k}px solid ${tsColor(b.border, colors) || colors.accent};` : '')
    + (sh ? `box-shadow:0 ${sh / 2 * k}px ${sh * k}px rgba(0,0,0,.5);` : ''),
  tsTxt(b.uppercase ? text.toUpperCase() : text, Number(b.size) || 15, ink, Number(b.weight) || 600, tsFam(b.font)));
}

function tsMockPopup(o, colors, r, ...kids) {
  const k = TS.mk;
  const p = tlComp(o, 'popup').cur;
  const bw = Number(p.border_w) || 0;
  return tsMp('popup', r, `flex-direction:column;align-items:stretch;gap:${6 * k}px;padding:${10 * k}px;background:${tsColor(p.fill, colors) || colors.surface};border-radius:${tsCornerPx(p.radius, o, 16) * k}px;box-shadow:0 ${8 * k}px ${30 * k}px rgba(0,0,0,.5);`
    + (bw ? `border:${bw * k}px solid ${tsColor(p.border, colors) || colors.accent};` : ''), ...kids);
}

/* The theme's Home under an overlay (Quick Menu, notifications, volume,
 * keyboard). */
function tsHomeUnder(stage, k) {
  const saved = TS.page;
  TS.page = 'home';
  tsDraw(stage, TS_BASE, k, false);
  TS.page = saved;
}

function tsMock(sc, o, colors, k) {
  TS.mk = k;
  const stage = h('div', { class: 'ts-stage ts-mock', tabindex: '0', 'aria-label': T('ts_canvas') });
  stage.style.width = 640 * k + 'px';
  stage.style.height = 480 * k + 'px';
  stage.style.background = tsBackground(o, colors);
  const add = (...n) => stage.append(...n);
  if (sc.id === 'settings') {
    const m = tlComp(o, 'settings_menu').cur;
    const rail = tsMp('settings_menu', [12, 12, 160, 456], `flex-direction:column;align-items:stretch;gap:${4 * k}px;padding:${8 * k}px;background:${tsColor(m.fill, colors) || 'transparent'};border-radius:${tsCornerPx(m.radius, o, 16) * k}px;`);
    [T('tl_i_wifi'), T('tl_i_audio'), T('tl_i_controllers'), T('ts_battery')].forEach((t, i) => rail.append(h('div', {
      class: 'ts-mi', style: `height:${36 * k}px;padding:0 ${10 * k}px;border-radius:${tsCornerPx(m.radius, o, 12) * k}px;background:${i === 1 ? (tsColor(m.focus_fill, colors) || colors['focus-fill']) : 'transparent'}` },
    tsTxt(t, 15, i === 1 ? (tsColor(m.focus_text, colors) || colors.text) : (tsColor(m.text, colors) || colors['text-secondary']), 600, tsFam(m.font)))));
    const pt = tlComp(o, 'page_title').cur;
    add(rail,
      tsMp('page_title', [190, 14, 430, 40], '', tsTxt(T('tl_k_settings'), Number(pt.size) || 26, tsColor(pt.color, colors) || colors.text, Number(pt.weight) || 700, tsFam(pt.font))),
      tsMockSection(o, colors, [190, 64, 430, 20], T('tl_p_section_title')),
      tsMockRow(o, colors, [190, 90, 430, 48], T('tl_p_list_row'), false, tsMockChevron(o, colors)),
      tsMockRow(o, colors, [190, 146, 430, 48], T('tl_p_toggle'), true, tsMockToggle(o, colors, true)),
      tsMockRow(o, colors, [190, 202, 430, 48], T('tl_off_color'), false, tsMockToggle(o, colors, false)),
      tsMockRow(o, colors, [190, 258, 430, 64], T('tl_p_slider'), false),
      tsMockSlider(o, colors, [206, 296, 398, 18]),
      tsMockButton(o, colors, [190, 340, 140, 44], T('tl_p_button'), true),
      tsMockButton(o, colors, [340, 340, 140, 44], T('tl_p_button'), false),
      tsMockPopup(o, colors, [400, 390, 220, 80], tsTxt(T('tl_p_popup'), 15, colors.text, 700), tsTxt(T('tl_on') + ' · ' + T('tl_off'), 13, colors['text-secondary'])));
  } else if (sc.id === 'quick_menu') {
    tsHomeUnder(stage, k);
    add(h('div', { class: 'ts-scrim' }));
    const q = tlComp(o, 'quick_menu').cur;
    const sheet = q.variant === 'sheet';
    const right = q.side === 'right';
    const m = sheet ? 12 : 0, w = 300;
    const x = right ? 640 - w - m : m;
    const rad = tsCornerPx(q.radius, o, 20) * k;
    const corners = sheet ? `${rad}px` : right ? `${rad}px 0 0 ${rad}px` : `0 ${rad}px ${rad}px 0`;
    const bw = Number(q.border_w) || 0;
    const panel = tsMp('quick_menu', [x, m, w, 480 - 2 * m], `background:${tsColor(q.fill, colors) || colors.surface};border-radius:${corners};`
      + (bw ? `border:${bw * k}px solid ${tsColor(q.border, colors) || colors.accent};` : ''));
    add(panel);
    const inner = (r) => [x + r[0], m + r[1], r[2], r[3]];
    add(h('div', { class: 'ts-mp-free', style: `left:${(x + 18) * k}px;top:${(m + 16) * k}px` }, tsTxt(T('tl_p_quick_menu'), 22, colors.text, 700)),
      tsMockSection(o, colors, inner([18, 62, 264, 20]), T('tl_p_section_title')),
      tsMockRow(o, colors, inner([12, 88, 276, 48]), T('tl_i_wifi'), true, tsMockToggle(o, colors, true), true),
      tsMockRow(o, colors, inner([12, 142, 276, 64]), T('tl_i_audio'), false, null, true),
      tsMockSlider(o, colors, inner([28, 180, 244, 16])),
      tsMockRow(o, colors, inner([12, 212, 276, 48]), T('tl_i_controllers'), false, tsMockToggle(o, colors, false), true),
      tsMockPopup(o, colors, inner([16, 268, 268, 110]), tsTxt(T('tl_p_popup'), 15, colors.text, 700),
        tsTxt(T('tl_on'), 14, colors['text-secondary']), tsTxt(T('tl_off'), 14, colors['text-secondary'])));
  } else if (sc.id === 'toast') {
    tsHomeUnder(stage, k);
    const t = tlComp(o, 'toast').cur;
    const pill = (t.variant || 'pill') === 'pill';
    const w = pill ? 260 : 300, hh = pill ? 44 : 64;
    const pos = t.position || 'top_right';
    const x = pos.endsWith('left') ? 16 : pos.endsWith('center') ? (640 - w) / 2 : 640 - w - 16;
    const y = pos.startsWith('bottom') ? 480 - hh - 16 : 16;
    const bw = Number(t.border_w) || 0;
    const ic = t.icon || 'round';
    add(tsMp('toast', [x, y, w, hh], `gap:${10 * k}px;padding:0 ${12 * k}px;background:${tsColor(t.fill, colors) || colors.surface};border-radius:${(pill ? hh / 2 : tsCornerPx(t.radius, o, 16)) * k}px;box-shadow:0 ${6 * k}px ${24 * k}px rgba(0,0,0,.45);`
      + (bw ? `border:${bw * k}px solid ${tsColor(t.border, colors) || colors.accent};` : ''),
    ic === 'none' ? null : h('i', { style: `flex:none;width:${26 * k}px;height:${26 * k}px;border-radius:${ic === 'square' ? 6 * k : 13 * k}px;background:${colors.accent}` }),
    tsTxt(T('tl_p_toast'), 15, tsColor(t.text, colors) || colors.text, 600)));
  } else if (sc.id === 'osd') {
    tsHomeUnder(stage, k);
    const v = tlComp(o, 'osd').cur;
    const variant = v.variant || 'card';
    const w = variant === 'bar' ? 320 : variant === 'pill' ? 280 : 300, hh = variant === 'bar' ? 24 : variant === 'pill' ? 48 : 90;
    const pos = v.position || 'bottom';
    const y = pos === 'top' ? 20 : pos === 'center' ? (480 - hh) / 2 : 480 - hh - 28;
    const bw = Number(v.border_w) || 0;
    const fill = variant === 'bar' ? 'transparent' : (tsColor(v.fill, colors) || colors.surface);
    const ink = tsColor(v.text, colors) || colors.text;
    const part = tsMp('osd', [(640 - w) / 2, y, w, hh], `flex-direction:${variant === 'card' ? 'column' : 'row'};justify-content:center;align-items:${variant === 'card' ? 'stretch' : 'center'};gap:${8 * k}px;padding:0 ${16 * k}px;background:${fill};border-radius:${(variant === 'pill' ? hh / 2 : tsCornerPx(v.radius, o, 18)) * k}px;`
      + (bw && variant !== 'bar' ? `border:${bw * k}px solid ${tsColor(v.border, colors) || colors.accent};` : ''));
    if (variant !== 'bar') part.append(tsTxt(T('tl_i_audio') + '  64%', 15, ink, 700));
    part.append(h('i', { style: `display:block;flex:1;min-height:${6 * k}px;max-height:${6 * k}px;border-radius:${3 * k}px;background:linear-gradient(90deg, ${colors.accent} 64%, ${colors['accent-muted'] || '#3a3f47'} 64%)` }));
    add(part);
  } else if (sc.id === 'keyboard') {
    tsHomeUnder(stage, k);
    const kb = tlComp(o, 'keyboard').cur;
    const rad = tsCornerPx(kb.radius, o, 8);
    const pad = tsMp('keyboard', [16, 250, 608, 214], `flex-direction:column;align-items:stretch;gap:${6 * k}px;padding:${10 * k}px;background:${tsColor(kb.fill, colors) || colors.surface};border-radius:${(rad + 8) * k}px;`);
    ['QWERTYUIOP', 'ASDFGHJKL', 'ZXCVBNM'].forEach((line, ri) => pad.append(h('div', { class: 'ts-mkrow', style: `gap:${6 * k}px` },
      ...[...line].map((ch, i) => h('i', { style: `flex:1;max-width:${52 * k}px;height:${54 * k}px;display:grid;place-items:center;border-radius:${rad * k}px;background:${ri === 1 && i === 3 ? (tsColor(kb.key_focus, colors) || colors.accent) : (tsColor(kb.key, colors) || colors.background)};color:${tsColor(kb.text, colors) || colors.text};font-size:${17 * k}px;font-style:normal;font-weight:600`, text: ch })))));
    add(pad);
  } else if (sc.id === 'login') {
    const u = tlComp(o, 'user_picker').cur;
    const variant = u.variant || 'carousel';
    const av = u.avatar || 'rounded';
    const avr = (s) => (av === 'circle' ? s / 2 : av === 'square' ? 0 : s * 0.22);
    const names = [T('tl_i_user') + ' 1', T('tl_i_user') + ' 2', T('tl_i_user') + ' 3'];
    const card = (r, i, s) => tsMp('user_picker', r, `flex-direction:${variant === 'list' ? 'row' : 'column'};justify-content:center;gap:${10 * k}px;padding:0 ${14 * k}px;background:${i === 1 ? (tsColor(u.focus_fill, colors) || colors['focus-fill']) : (tsColor(u.fill, colors) || colors.surface)};border-radius:${tsCornerPx(u.radius, o, 18) * k}px;`,
      h('i', { style: `flex:none;width:${s * k}px;height:${s * k}px;border-radius:${avr(s) * k}px;background:${colors.accent}` }),
      tsTxt(names[i], 15, colors.text, 700));
    if (variant === 'list') names.forEach((_, i) => add(card([170, 120 + i * 84, 300, 72], i, 48)));
    else if (variant === 'grid') names.forEach((_, i) => add(card([60 + i * 180, 150, 160, 180], i, 80)));
    else names.forEach((_, i) => add(card([40 + i * 200, i === 1 ? 110 : 140, 160, i === 1 ? 240 : 180], i, i === 1 ? 110 : 80)));
  } else if (sc.id === 'app_page') {
    const a = tlComp(o, 'app_page').cur;
    const tint = tsColor(a.color, colors) || colors.accent;
    const bg = a.variant === 'none' ? 'transparent' : a.variant === 'solid' ? tint + '55' : `linear-gradient(180deg, ${tint}66, transparent)`;
    const pt = tlComp(o, 'page_title').cur;
    add(tsMp('app_page', [0, 0, 640, 150], `background:${bg};flex-direction:column;align-items:flex-start;justify-content:flex-end;padding:0 ${24 * k}px ${16 * k}px;gap:${4 * k}px`,
      tsTxt(T('tl_r_apps'), 12, tint, 700, 'text-transform:uppercase;letter-spacing:.08em')),
    tsMp('page_title', [24, 100, 400, 40], '', tsTxt(T('tl_p_app_page'), Number(pt.size) || 26, tsColor(pt.color, colors) || colors.text, Number(pt.weight) || 700, tsFam(pt.font))),
    tsMockRow(o, colors, [24, 170, 592, 48], T('tl_p_list_row'), true),
    tsMockRow(o, colors, [24, 226, 592, 48], T('tl_p_list_row'), false),
    tsMockButton(o, colors, [24, 300, 160, 44], T('tl_p_button'), true),
    tsMockButton(o, colors, [196, 300, 160, 44], T('tl_p_button'), false));
  }
  stage.addEventListener('click', (ev) => {
    const p = ev.target.closest('[data-part]');
    TL.part = p ? p.dataset.part : null;
    TL.idx = -1;
    tsPaint();
  });
  return stage;
}

function tsPaintStyle(root, sc, o, colors) {
  const view = root.querySelector('.ts-view');
  const k = Math.min(Math.max(240, view.clientWidth - 24) / 640, (window.innerHeight * 0.62) / 480, 1.4);
  view.replaceChildren(h('div', { class: 'ts-stagewrap' }, tsMock(sc, o, colors, k)));
  root.querySelector('.ts-minis').replaceChildren();
  root.querySelector('.ts-left').replaceChildren(h('h3', { text: T('ts_scene_parts') }), tsPartList(sc),
    h('p', { class: 'ts-hint', text: T('ts_style_hint') }));
  root.querySelector('.ts-right').replaceChildren(...(TL.part ? tlPartPanel(o, colors)
    : [h('h3', { text: sc.label() }), h('p', { class: 'ts-hint', text: T('ts_style_hint') }),
      h('h3', { text: T('tl_colors_here') }), tlTokenChips(['background', 'surface', 'accent', 'text', 'text-secondary', 'focus-fill'], colors)]));
}

/* Overall Style: Home at every screen shape, the theme's colours,
 * fonts, corners, motion, sounds and shared components. */
function tsPaintGeneral(root, sc, o, colors) {
  const view = root.querySelector('.ts-view');
  const saved = TS.page;
  TS.page = 'home';
  const grid = h('div', { class: 'ts-overall' }, ...Object.keys(TS_CLASSES).map((c) => {
    const [w, hh] = TS_CLASSES[c];
    const kk = Math.min((view.clientWidth - 40) / 2 / w, 220 / hh);
    const st = h('div', { class: 'ts-stage mini' });
    tsDraw(st, c, kk, false);
    return h('figure', { class: 'ts-ov-shot' }, st, h('figcaption', { text: c + ' · ' + w + '×' + hh }));
  }));
  TS.page = saved;
  view.replaceChildren(grid);
  root.querySelector('.ts-minis').replaceChildren();
  root.querySelector('.ts-left').replaceChildren(h('h3', { text: sc.label() }), tsPartList(sc));
  /* The theme panel without its "click the screen" hint. */
  root.querySelector('.ts-right').replaceChildren(...tsFold(TL.part ? tlPartPanel(o, colors) : tlThemePanel(o, colors).slice(1)));
}

/* First visit: how the Studio works in three steps (the user, after
 * trying the scenes: "Non ho ancora capito la reale flessibilità").
 * "Got It" hides it until the next visit, "Don't Show Again" for good;
 * the "?" of the top bar brings it back. */
const TS_GUIDE_KEY = 'nuubos.studio.guide';

function tsGuide(force) {
  if (!TS.root) return;
  const old = TS.root.querySelector('.ts-guide');
  if (old) old.remove();
  if (!force) {
    let never = false;
    try { never = localStorage.getItem(TS_GUIDE_KEY) === 'never'; } catch (e) { never = false; }
    if (never || TS.guideSeen) return;
  }
  const close = (never) => {
    TS.guideSeen = true;
    if (never) { try { localStorage.setItem(TS_GUIDE_KEY, 'never'); } catch (e) { /* private mode: until the next visit */ } }
    card.remove();
  };
  const step = (n, ic) => h('li', {}, h('span', { class: 'ts-guide-n', text: String(n) }), icon(ic), h('span', { text: T('ts_guide_' + n) }));
  const card = h('div', { class: 'ts-guide', role: 'dialog', 'aria-label': T('ts_guide_title') },
    h('div', { class: 'ts-guide-card' },
      h('h3', { text: T('ts_guide_title') }),
      h('ol', {}, step(1, 'layer-group'), step(2, 'plus'), step(3, 'pen')),
      h('div', { class: 'ts-guide-acts' },
        button(T('ts_guide_never'), () => close(true), { key: 'ts-guide-never' }),
        button(T('ts_guide_ok'), () => close(false), { key: 'ts-guide-ok', cls: 'primary' }))));
  TS.root.appendChild(card);
}
