'use strict';
/* Theme Studio (docs/dev/theming.md "Web editor"): the console's screen
 * drawn in the theme's look, its elements moved and sized with the mouse
 * (snapping to the grid, the screen and each other), a property panel for
 * the selected one, the theme's colours and styles when nothing is
 * selected, the four screen shapes side by side, undo/redo. Every change
 * goes through teChange() (pages.js): saved, compiled and shown on the
 * console a moment later. Coordinates follow the compiler: numbers are u
 * (screen height / 480) or "N%" of the screen; an edit at any shape but
 * 4:3 is stored in overrides[shape] for that element only. */

const TS_CLASSES = { '4:3': [640, 480], '1:1': [640, 640], '3:2': [720, 480], '16:9': [1280, 720] };
const TS_BASE = '4:3';
const TS_ANCHORS = {
  'top-left': [0, 0], top: [0.5, 0], 'top-right': [1, 0], left: [0, 0.5], center: [0.5, 0.5], right: [1, 0.5],
  'bottom-left': [0, 1], bottom: [0.5, 1], 'bottom-right': [1, 1],
};
const TS_DEFAULTS = {
  accent: '#3a86ff', background: '#0d0e10', surface: '#24272d', text: '#f5f6f8', 'text-secondary': '#a8adb5',
  'focus-fill': '#18283c', 'accent-text': '#cfe2ff',
};
const TS_PAGES = [
  { id: 'home', label: () => T('ts_page_home'), bind: 'rows' },
  { id: 'game_list', label: () => T('ts_page_games'), bind: 'games' },
  { id: 'game_details', label: () => C(522, 'Game Details'), bind: 'details' },
  { id: 'start_game', label: () => T('ts_page_start'), bind: 'saves' },
];
/* Where each page's content goes when a free layout starts. */
const TS_START = {
  home: { pos: [0, 40], size: ['100%', 388], layout: 'carousel' },
  game_list: { pos: ['4%', 48], size: ['92%', 376], layout: 'grid' },
  game_details: { pos: ['4%', 48], size: ['92%', 376] },
  start_game: { pos: ['12%', 64], size: ['76%', 340] },
};
/* The element library: shapes, every piece of nuubOS's bars and the
 * focused game's details (theming.md "Everything is an element"). `key`
 * tells apart the library entries that are one kind with a bind. */
const TS_KINDS = [
  { kind: 'rect', icon: 'layer-group', label: () => T('ts_rect') },
  /* Shapes (theming.md "Shapes"): a rect drawn as a line, an ellipse... */
  ...['line', 'ellipse', 'triangle', 'diamond', 'arrow', 'star', 'chevron', 'hexagon'].map((sh) => (
    { key: 'shape_' + sh, kind: 'rect', shape: sh, icon: 'layer-group', label: () => T('ts_sh_' + sh) })),
  { kind: 'text', icon: 'pen', label: () => T('ts_text') },
  { kind: 'image', icon: 'image', label: () => T('ts_image') },
  { kind: 'clock', icon: 'clock', label: () => T('ts_clock') },
  { kind: 'battery', icon: 'battery-full', label: () => T('ts_battery') },
  { kind: 'battery_percent', icon: 'battery-half', label: () => T('tl_i_battery_percent') },
  { kind: 'wifi', icon: 'wifi', label: () => T('tl_i_wifi') },
  { kind: 'user', icon: 'user', label: () => T('tl_i_user') },
  { kind: 'controllers', icon: 'gamepad', label: () => T('tl_i_controllers') },
  { kind: 'audio', icon: 'headphones', label: () => T('tl_i_audio') },
  { kind: 'hint', icon: 'circle-info', label: () => T('ts_hint'), bind: 'confirm' },
  { kind: 'cover', icon: 'film', label: () => T('tl_cover') },
  { key: 'list', kind: 'list', icon: 'gamepad', label: () => T('tl_list'), home: true },
  { key: 'game_name', kind: 'text', icon: 'star', label: () => T('ts_game_name'), bind: 'game.name' },
  { key: 'game_system', kind: 'text', icon: 'microchip', label: () => T('ts_game_system'), bind: 'game.system' },
  { key: 'game_last', kind: 'text', icon: 'clock', label: () => T('ts_game_last'), bind: 'game.last_played' },
  { key: 'game_time', kind: 'text', icon: 'play', label: () => T('ts_game_time'), bind: 'game.playtime' },
  /* Game Details' own parts (theming.md "Game Details parts"). */
  { kind: 'actions', icon: 'play', label: () => T('tl_p_actions'), page: 'game_details' },
  { kind: 'description', icon: 'file', label: () => T('tl_p_description'), page: 'game_details' },
  { kind: 'chips', icon: 'star-outline', label: () => T('tl_p_chips'), page: 'game_details' },
  { kind: 'caption', icon: 'circle-info', label: () => T('tl_p_caption'), page: 'game_details' },
  { kind: 'backdrop', icon: 'image', label: () => T('tl_p_backdrop'), page: 'game_details' },
  { key: 'game_meta', kind: 'text', icon: 'sliders', label: () => T('tl_p_meta'), bind: 'game.meta', page: 'game_details' },
  /* Start Game's large preview (theming.md "Start Game parts"). */
  { kind: 'save_preview', icon: 'image', label: () => T('tl_p_save_preview'), page: 'start_game' },
  { key: 'sg_name', kind: 'text', icon: 'star', label: () => T('ts_game_name'), bind: 'game.name', page: 'start_game' },
  { key: 'sg_system', kind: 'text', icon: 'microchip', label: () => T('ts_game_system'), bind: 'game.system', page: 'start_game' },
];
/* The pieces a page cannot do without: its list, or Game Details'
 * actions. */
const tsEssential = (e) => e.kind === 'list' || e.kind === 'actions';
/* nuubOS's bar items (drawn by the console as in its own bars). */
const TS_BAR_KINDS = ['user', 'controllers', 'audio', 'wifi', 'battery', 'battery_percent'];
/* What a text element can show besides its own words. */
const TS_TEXT_BINDS = [['', 'ts_text'], ['user.name', 'tl_i_user'], ['clock', 'ts_clock'], ['battery', 'ts_battery'],
  ['game.name', 'ts_game_name'], ['game.system', 'ts_game_system'], ['game.meta', 'tl_p_meta'], ['game.last_played', 'ts_game_last'], ['game.playtime', 'ts_game_time'],
  ['system.name', 'ts_b_sys_name'], ['system.count', 'ts_b_sys_count'], ['section.title', 'ts_b_section'],
  ['game.year', 'ts_b_year'], ['game.genre', 'ts_b_genre'], ['game.players', 'ts_b_players']];
const TS_HINT_BINDS = ['confirm', 'details', 'back', 'find', 'settings', 'menu'];
const tsKindOf = (e) => TS_KINDS.find((x) => x.key && x.kind === e.kind && x.bind === e.bind && (x.shape || 'rect') === (e.shape || 'rect'))
  || TS_KINDS.find((x) => x.kind === e.kind && !x.key);
/* A shape's outline in a 100 x 100 box (the console draws the same path). */
const TS_SHAPE_PATHS = {
  ellipse: 'M 0 50 A 50 50 0 1 0 100 50 A 50 50 0 1 0 0 50 Z', triangle: 'M 50 0 L 100 100 L 0 100 Z',
  diamond: 'M 50 0 L 100 50 L 50 100 L 0 50 Z', arrow: 'M 0 30 L 60 30 L 60 5 L 100 50 L 60 95 L 60 70 L 0 70 Z',
  star: 'M 50 0 L 61 35 L 98 35 L 68 57 L 79 92 L 50 70 L 21 92 L 32 57 L 2 35 L 39 35 Z',
  chevron: 'M 0 0 L 60 0 L 100 50 L 60 100 L 0 100 L 40 50 Z', hexagon: 'M 25 0 L 75 0 L 100 50 L 75 100 L 25 100 L 0 50 Z',
};
let tsGradN = 0;
function tsShapeSvg(shape, fill, stroke, sw, fill2, grad) {
  const ns = 'http://www.w3.org/2000/svg';
  const svg = document.createElementNS(ns, 'svg');
  svg.setAttribute('viewBox', '0 0 100 100');
  svg.setAttribute('preserveAspectRatio', 'none');
  svg.setAttribute('class', 'ts-shape');
  const p = document.createElementNS(ns, 'path');
  p.setAttribute('d', TS_SHAPE_PATHS[shape] || 'M 0 0 H 100 V 100 H 0 Z');
  p.setAttribute('fill', fill || 'currentColor');
  /* A gradient as the console draws it: down, across or diagonal. */
  const dir = { down: [0, 0, 0, 1], across: [0, 0, 1, 0], diagonal: [0, 0, 1, 1] }[grad];
  if (dir && fill2) {
    const id = 'tsg' + (++tsGradN);
    const lg = document.createElementNS(ns, 'linearGradient');
    lg.setAttribute('id', id);
    ['x1', 'y1', 'x2', 'y2'].forEach((a, i) => lg.setAttribute(a, String(dir[i])));
    [[0, fill], [1, fill2]].forEach(([o, c]) => { const st = document.createElementNS(ns, 'stop'); st.setAttribute('offset', String(o)); st.setAttribute('stop-color', c); lg.append(st); });
    const defs = document.createElementNS(ns, 'defs');
    defs.append(lg);
    svg.append(defs);
    p.setAttribute('fill', `url(#${id})`);
  }
  if (stroke && sw) { p.setAttribute('stroke', stroke); p.setAttribute('stroke-width', sw); p.setAttribute('vector-effect', 'non-scaling-stroke'); }
  svg.append(p);
  return svg;
}
const SNAP = 6;
/* nuubOS's bars (u at 480 lines): where the Studio draws its guides. */
const TS_BAND_PAGES = ['home', 'game_list'];
const TS_BANDS = (H) => [{ key: 'ts_band_top', y: 0, h: 40 }, { key: 'ts_band_bottom', y: H - 44, h: 44 }];

const TS = {
  id: '', page: 'home', scene: 'home', cls: TS_BASE, sel: null, undo: [], redo: [], base: null, baseId: '', root: null,
  dragItem: null, sys: '', systems: null, mk: 1, wantScene: null,
  /* themetools.js: several selected, zoom, whose shape a move is for
   * ('all' | 'one'), the console's shape, its library, the clipboard. */
  multi: new Set(), zoom: 1, scope: 'all', console: '', shapePicked: false, games: null, clip: null,
  /* themecanvas.js: the selection moved by hand and where it is in each
   * list, the games opened, the theme as it was, the last tap. */
  play: null, at: {}, openScope: '', start: '', peek: null, tap: null,
};

/* ------------------------------------------------------------ model */

function tsDoc() { return teObj() || {}; }

function tsColors(o) {
  const first = (x) => (x && x.moods && Object.keys(x.moods).length ? x.moods[Object.keys(x.moods)[0]].colors || {} : {});
  return { ...TS_DEFAULTS, ...first(TS.base), ...first(o) };
}

function tsColor(v, colors) {
  if (typeof v !== 'string') return null;
  if (/^#[0-9a-fA-F]{6}([0-9a-fA-F]{2})?$/.test(v)) return v;
  return colors[v] || null;
}

function tsScreen(o, page) {
  const own = o.screens && o.screens[page] && Array.isArray(o.screens[page].elements) ? o.screens[page].elements : null;
  if (own) return { els: own, own: true };
  const b = TS.base && TS.base.screens && TS.base.screens[page] && Array.isArray(TS.base.screens[page].elements) ? TS.base.screens[page].elements : null;
  return { els: b || [], own: false };
}

/* An element with its override for the shape on view. */
function tsMerged(o, e, cls) {
  const ov = o.overrides && o.overrides[cls] && o.overrides[cls][e.id];
  return ov ? { ...e, ...ov } : e;
}

function tsLen(v, parent, u) {
  if (typeof v === 'number') return v * u;
  if (typeof v === 'string' && /%$/.test(v)) return parseFloat(v) / 100 * parent;
  return 0;
}

function tsRect(e, W, H) {
  const u = H / 480;
  const a = TS_ANCHORS[e.anchor] || [0, 0];
  const p = TS_ANCHORS[e.pivot] || a;
  const pos = Array.isArray(e.pos) ? e.pos : [0, 0];
  const size = Array.isArray(e.size) ? e.size : [40, 40];
  const w = tsLen(size[0], W, u), h = tsLen(size[1], H, u);
  return { x: a[0] * W + tsLen(pos[0], W, u) - p[0] * w, y: a[1] * H + tsLen(pos[1], H, u) - p[1] * h, w, h };
}

/* Back from pixels to the element's own units: "N%" stays a percentage. */
function tsUnits(old, px, parent, u) {
  if (typeof old === 'string' && /%$/.test(old)) return Math.round(px / parent * 1000) / 10 + '%';
  return Math.round(px / u * 2) / 2;
}

function tsGeometry(e, r, W, H) {
  const u = H / 480;
  const a = TS_ANCHORS[e.anchor] || [0, 0];
  const p = TS_ANCHORS[e.pivot] || a;
  const pos = Array.isArray(e.pos) ? e.pos : [0, 0];
  const size = Array.isArray(e.size) ? e.size : [40, 40];
  return {
    pos: [tsUnits(pos[0], r.x - a[0] * W + p[0] * r.w, W, u), tsUnits(pos[1], r.y - a[1] * H + p[1] * r.h, H, u)],
    size: [tsUnits(size[0], r.w, W, u), tsUnits(size[1], r.h, H, u)],
  };
}

/* One change of the document, undoable. */
function tsEdit(fn) {
  const before = TE.json;
  const o = tsDoc();
  fn(o);
  const after = JSON.stringify(o, null, 2);
  if (after === before) return;
  TS.undo.push(before);
  if (TS.undo.length > 100) TS.undo.shift();
  TS.redo = [];
  TE.json = after;
  teSchedule(tsPaintStatus);
  tsPaint();
}

function tsUndo(redo) {
  const from = redo ? TS.redo : TS.undo;
  const to = redo ? TS.undo : TS.redo;
  if (!from.length) return;
  to.push(TE.json);
  TE.json = from.pop();
  teSchedule(tsPaintStatus);
  tsPaint();
}

/* The page's elements, copied into the theme before the first change. */
function tsBaseEls(o, page) {
  o.screens = o.screens || {};
  o.screens[page] = o.screens[page] || {};
  if (!Array.isArray(o.screens[page].elements)) {
    const b = tsScreen(o, page);
    o.screens[page].elements = JSON.parse(JSON.stringify(b.els));
    delete o.screens[page].preset;
  }
  return o.screens[page].elements;
}

/* The same, and a page still drawn by nuubOS is first taken apart into
 * its elements (themescenes.js tsDecompose): what the canvas showed. */
function tsOwnEls(o, page) {
  const els = tsBaseEls(o, page);
  if (TS_LAYOUT_PAGES.has(page) && !els.some(tsEssential)) tsDecompose(o, page);
  return o.screens[page].elements;
}

function tsSetGeometry(o, id, g) {
  const els = tsOwnEls(o, TS.page);
  const e = els.find((x) => x.id === id);
  if (!e) return;
  /* On another shape than 4:3 a move is for every shape (the units keep
   * the element's place on each), or for this one when asked, or when the
   * element already has its own place here. */
  const own = o.overrides && o.overrides[TS.cls] && o.overrides[TS.cls][id];
  if (TS.cls === TS_BASE || (TS.scope === 'all' && !own)) Object.assign(e, g);
  else {
    o.overrides = o.overrides || {};
    o.overrides[TS.cls] = o.overrides[TS.cls] || {};
    o.overrides[TS.cls][id] = { ...(o.overrides[TS.cls][id] || {}), ...g };
  }
}

function tsNewId(els, kind) {
  let n = 1;
  while (els.some((e) => e.id === kind + '-' + n)) n++;
  return kind + '-' + n;
}

function tsStartFree() {
  const pg = TS_PAGES.find((p) => p.id === TS.page);
  tsEdit((o) => {
    const els = tsOwnEls(o, TS.page);
    if (els.some(tsEssential)) return;
    const s = TS_START[TS.page];
    const e = { id: 'content', kind: 'list', bind: pg.bind, pos: s.pos, size: s.size };
    if (s.layout) e.layout = s.layout;
    els.push(e);
    TS.sel = 'content';
  });
}

/* A new element of the library (x = a TS_KINDS entry or a kind). */
const TS_SIZES = {
  rect: [160, 100], image: [120, 120], cover: [150, 150], user: [200, 34], controllers: [110, 34], audio: [36, 34],
  wifi: [36, 34], battery: [96, 34], battery_percent: [60, 34], hint: [150, 36],
  actions: [420, 50], description: [380, 150], chips: [380, 30], caption: [420, 22],
};
function tsAdd(x, at) {
  const k = typeof x === 'string' ? TS_KINDS.find((y) => y.kind === x && !y.key) || { kind: x } : x;
  const kind = k.kind;
  if (kind === 'list') { tsAddList(); return; }
  tsEdit((o) => {
    const els = tsOwnEls(o, TS.page);
    const id = tsNewId(els, k.key || kind);
    const n = els.length % 12;
    const e = { id, kind, pos: [40 + n * 10, 60 + n * 10], size: TS_SIZES[kind] || [180, 32] };
    if (k.bind) e.bind = k.bind;
    if (kind === 'rect') {
      e.fill = 'accent';
      if (k.shape) e.shape = k.shape; else e.radius = 12;
      if (k.shape === 'line') { e.size = [200, 12]; e.border_w = 3; }
      if (k.shape && k.shape !== 'line') e.size = [100, 100];
    }
    if (kind === 'text') {
      if (!k.bind) e.text = T('ts_text');
      e.font_size = k.bind === 'game.name' ? 24 : 18;
      if (k.bind === 'game.name') e.weight = 700;
      e.color = k.bind && k.bind !== 'game.name' ? 'text-secondary' : 'text';
      if (k.bind && k.bind.startsWith('game.')) e.size = [300, 32];
    }
    if (kind === 'clock') { e.font_size = 20; e.color = 'text'; }
    if (kind === 'cover') e.radius = 12;
    if (kind === 'actions') e.font_size = 16;
    if (kind === 'description') { e.font_size = 14; e.color = 'text-secondary'; }
    if (kind === 'caption') { e.font_size = 13; e.color = 'text-secondary'; }
    if (kind === 'chips') e.font_size = 16;
    if (kind === 'backdrop') { e.pos = [0, 0]; e.size = ['100%', '100%']; e.opacity = 0.5; }
    if (kind === 'save_preview') { e.size = ['60%', '50%']; e.radius = 16; }
    tsPlace(e, at);
    els.push(e);
    TS.sel = id;
  });
  if (kind === 'image') tsPickImage(TS.sel);
}

/* "Customize this screen": every piece of the page becomes an element
 * of its own: nuubOS's bar items, the button hints nuubOS shows there
 * and the list. bars "theme" then hides nuubOS's own bars on the page.
 * Pieces already there are kept; numbers are u at 640x480, anchored to
 * the edge they sit on so each screen shape keeps them in place. */
const TS_PRESET_LAYOUT = { carousel: 'carousel', grid: 'grid', list: 'list', shelf: 'shelf', wheel: 'wheel', showcase: 'carousel', fullart: 'carousel' };
function tsCustomize(page) {
  if (!TS_PAGES.find((p) => p.id === page)) return;
  TS.page = page;
  tsEdit((o) => tsCustomizeDoc(o, page));
  TS.sel = null;
}

function tsCustomizeDoc(o, page) {
  const pg = TS_PAGES.find((p) => p.id === page);
  {
    const scr = (o.screens && o.screens[page]) || {};
    const preset = scr.preset || (TS.base && TS.base.screens && TS.base.screens[page] && TS.base.screens[page].preset);
    const els = tsBaseEls(o, page);
    if (!els.some(tsEssential)) {
      const st = TS_START[page];
      const e = { id: 'content', kind: 'list', bind: pg.bind, pos: [0, 50], size: ['100%', 380] };
      if (page !== 'home') { e.pos = st.pos; e.size = st.size; }
      if (st.layout) e.layout = TS_PRESET_LAYOUT[preset] || st.layout;
      els.unshift(e);
    }
    o.screens[page].bars = 'theme';
    const has = (kind, bind) => els.some((e) => e.kind === kind && (bind === undefined || e.bind === bind));
    const put = (e) => { if (!has(e.kind, e.bind)) { e.id = tsNewId(els, e.bind || e.kind); els.push(e); } };
    const top = (kind, x, w, extra = {}) => put({ kind, anchor: x < 0 ? 'top-right' : 'top-left', pos: [x, 8], size: [w, 34], ...extra });
    top('user', 16, 220);
    put({ kind: 'clock', anchor: 'top', pos: [0, 8], size: [120, 34], align: 'center', font_size: 20, weight: 600, color: 'text' });
    /* As close together as on nuubOS's bar: on a square screen the clock
     * keeps its room. */
    top('controllers', -172, 76, { align: 'right' });
    top('audio', -138, 36, { align: 'right' });
    top('wifi', -104, 32, { align: 'right' });
    /* One battery: its icon and the percentage (show both), as nuubOS's bar. */
    if (!has('battery_percent')) top('battery', -8, 90, { align: 'right', show: 'both' });
    else top('battery', -16, 44, { align: 'right' });
    /* Hints in % of the width: four fit a square screen too. */
    const hints = {
      home: [['confirm', 1], ['details', 25.5], ['find', -25.5], ['settings', -1]],
      game_list: [['confirm', 1], ['details', 25.5], ['find', -25.5], ['back', -1]],
      game_details: [['confirm', 1], ['back', -1]],
      start_game: [['confirm', 1], ['back', -1]],
    }[page];
    for (const [bind, x] of hints) {
      put({ kind: 'hint', bind, anchor: x < 0 ? 'bottom-right' : 'bottom-left', pos: [x + '%', -8], size: ['24%', 36], align: x < 0 ? 'right' : 'left' });
    }
    /* The list keeps clear of the bar pieces (a clean screen's list
     * starts at the top). */
    const list = els.find((e) => e.kind === 'list');
    if (list && !list.anchor && Array.isArray(list.pos) && typeof list.pos[1] === 'number' && list.pos[1] < 48) {
      const h0 = Array.isArray(list.size) && typeof list.size[1] === 'number' ? list.size[1] : 380;
      list.pos = [list.pos[0], 50];
      list.size = [Array.isArray(list.size) ? list.size[0] : '100%', Math.min(h0, 380)];
    }
  }
}

function tsPickImage(id) {
  const input = h('input', { type: 'file', accept: '.png,.jpg,.jpeg' });
  input.addEventListener('change', async () => {
    const f = input.files[0];
    if (!f) return;
    const name = tsFileName('img/' + (f.name.toLowerCase().replace(/\.[a-z]+$/, '').replace(/[^a-z0-9]+/g, '-').replace(/^-+|-+$/g, '').slice(0, 40) || 'picture'), /\.png$/i.test(f.name) ? 'png' : 'jpg');
    try {
      await upload(THEMES_EDIT + '/' + TS.id, f, { name, replace: true, mkdirs: true });
    } catch (e) { toast(T('upload_failed', f.name), reason(e.code), true); return; }
    tsEdit((o) => {
      const e = tsOwnEls(o, TS.page).find((x) => x.id === id);
      if (e) e.image = name;
    });
  });
  input.click();
}

/* ----------------------------------------------------------- canvas */

function tsBackground(o, colors) {
  const bg = (o.components && o.components.background) || (TS.base && TS.base.components && TS.base.components.background) || {};
  /* While the selection is moved: the picture of the system it is on. */
  const at = TS.play && bg.systems && TS_LAYOUT_PAGES.has(TS.page) ? tsSystemNow() : null;
  const pic = at && bg.systems[at.sys];
  if (pic) {
    const home = o.components && o.components.background ? THEMES_EDIT + '/' + TS.id : '/usr/share/nuubos/themes/' + TS.baseId;
    const dim = `rgba(0, 0, 0, ${Number(bg.dim) || 0})`;
    return `linear-gradient(${dim}, ${dim}), center / cover no-repeat url("${img(home + '/' + pic, 960)}"), ${colors.background}`;
  }
  const own = !!(o.components && o.components.background && o.components.background.image);
  const dir = own ? THEMES_EDIT + '/' + TS.id : '/usr/share/nuubos/themes/' + TS.baseId;
  if (bg.variant === 'image' && bg.image) return `center / cover no-repeat url("${img(dir + '/' + bg.image, 960)}"), ${colors.background}`;
  if (bg.variant === 'gradient') {
    const from = tsColor(bg.from, colors) || colors.background, to = tsColor(bg.to, colors) || colors.surface;
    return `linear-gradient(${Number(bg.angle) || 180}deg, ${from}, ${to})`;
  }
  return colors.background;
}

/* One game card as nuubOS draws it (HomeCardView): game_card's corners,
 * ink outline, hard shadow, caption, sticker and frame, the focus ring or
 * border and the focused card's lift. w, hh = card px, u = px per theme
 * pixel. */
function tsGameCard(o, colors, w, hh, u, lit, title, extra, ring, it) {
  const g = o ? tlComp(o, 'game_card').cur : {};
  const f = o ? tlComp(o, 'focus').cur : {};
  const rad = tsCornerPx(g.radius, o || {}, 10) * u;
  const ink = tsColor(g.ink, colors);
  const iw = ink ? (g.ink_width === undefined ? 3 : Number(g.ink_width)) * u : 0;
  const off = ink && !g.frame ? (Number(g.offset) || 0) * u : 0;
  const lift = lit ? (Number(g.lift) || 0) * u : 0;
  const card = h('div', { class: 'ts-gcard', style: `width:${w}px;height:${hh}px;${lift ? `transform:translateY(${-lift}px);` : ''}${extra || ''}` });
  const face = h('div', { class: 'ts-gface', style: `right:${off}px;bottom:${off}px;border-radius:${rad}px;background:linear-gradient(160deg, ${colors.accent}55, ${colors.surface});`
    + (iw ? `box-shadow:inset 0 0 0 ${iw}px ${ink}${off ? `, ${off}px ${off}px 0 ${ink}` : ''};` : '') });
  const pic = tsItemArt(it, w, hh);
  if (pic) face.append(pic);
  const art = (name) => (TS.id ? img(THEMES_EDIT + '/' + TS.id + '/' + name, 300) : '');
  if (g.frame) face.append(h('img', { class: 'ts-gframe', src: art(g.frame), alt: '', draggable: 'false', style: g.frame_on_top ? 'z-index:2' : '' }));
  if (g.texture) face.append(h('i', { class: 'ts-gtex', style: `background-image:url("${art(g.texture)}")` }));
  const tilt = Number(g.tilt) ? `transform:rotate(${-Number(g.tilt)}deg);` : '';
  if (g.caption && title) {
    face.append(h('span', { class: 'ts-gcap', style: `font-size:${11 * u}px;background:${tsColor(g.caption_fill, colors) || colors.accent};color:${tsColor(g.caption_ink, colors) || ink || colors['accent-text'] || '#000'};${tilt}`, text: title }));
  }
  if (lit && g.sticker) face.append(h('img', { class: 'ts-gsticker', src: art(g.sticker), alt: '', draggable: 'false', style: tilt }));
  /* ring false: the list shows no focus ring (ThemeList.ring). */
  if (lit && ring !== false) {
    const fw = (Number(f.width) || 3) * u;
    const fc = tsColor(f.color, colors) || colors['accent-light'] || colors.accent;
    face.style.outline = `${fw}px solid ${fc}`;
    face.style.outlineOffset = f.variant === 'border' ? `${-fw}px` : '0';
  }
  card.append(face);
  return card;
}

/* A Home row's title in section_title's style. */
function tsRowTitle(o, colors, text, u) {
  const s = o ? tlComp(o, 'section_title').cur : {};
  const ink = tsColor(s.color, colors) || colors.text;
  const fill = tsColor(s.fill, colors);
  const dc = tsColor(s.decoration_color, colors) || ink;
  return h('div', { class: 'ts-rowtitle', style: `gap:${8 * u}px` },
    h('span', { text: s.uppercase ? text.toUpperCase() : text,
      style: `font-size:${(Number(s.size) || 17) * u}px;font-weight:${Number(s.weight) || 700};color:${ink};${tsFam(s.font)}`
        + (Number(s.letter_spacing) ? `letter-spacing:${Number(s.letter_spacing) * u}px;` : '')
        + (fill ? `background:${fill};padding:${2 * u}px ${6 * u}px;border-radius:${4 * u}px;` : '')
        + (s.decoration === 'underline' ? `text-decoration:underline;text-decoration-color:${dc};text-underline-offset:${3 * u}px;` : '') }),
    s.decoration === 'line' ? h('i', { style: `flex:1;height:${Math.max(1, u)}px;background:${dc}` }) : null);
}

/* The native content in a rectangle: rows of cards on Home, a grid of
 * games, the details or the saves. */
function tsContent(bind, r, colors, k, o, e = {}) {
  const idx = tsIndex(e), on = tsLit(e);
  const box = h('div', { class: 'ts-content' });
  const s = colors.surface, a = colors.accent;
  if (bind === 'rows' || bind === 'recent') {
    const ch = Math.min(r.h * 0.5, 190 * k), cw = ch * (o && Number(tlComp(o, 'game_card').cur.aspect) || 0.75);
    box.append(tsRowTitle(o, colors, C(0, 'Recently Played'), k));
    const row = h('div', { class: 'ts-ph-row', style: `gap:${12 * k}px;padding-top:${8 * k}px` });
    const first = Math.max(0, idx - Math.max(0, Math.floor(r.w * 0.96 / (cw + 12 * k)) - 1));
    for (let i = first; i < first + 8; i++) {
      const it = tsItemAt({ id: e.id, bind: 'recent' }, i);
      if (it) row.append(tsGameCard(o, colors, cw, ch, k, on && i === idx, it.title, 'flex:none', undefined, it));
    }
    box.append(row);
    const sys = h('div', { class: 'ts-ph-row', style: `gap:${10 * k}px;margin-top:${6 * k}px` });
    for (let i = 0; i < 8; i++) {
      const sh = Math.max(0, Math.min(70 * k, r.h - ch - 80 * k));
      sys.append(h('div', { class: 'ts-ph-card', style: `position:relative;overflow:hidden;width:${110 * k}px;height:${sh}px;background:${s}` }, tsItemArt(((TS.games || {}).systems || [])[i], 110 * k, sh)));
    }
    box.append(h('div', { style: `margin-top:${10 * k}px` }, tsRowTitle(o, colors, C(840, 'Systems'), k)), sys);
  } else if (bind === 'games' || bind === 'systems') {
    const cols = Math.max(2, Math.round(r.w / (110 * k)));
    const cw = (r.w - 10 * k * (cols - 1)) / cols;
    const grid = h('div', { class: 'ts-ph-grid', style: `gap:${10 * k}px;grid-template-columns:repeat(${cols}, 1fr);padding-top:${8 * k}px` });
    const first = cols * Math.max(0, Math.floor(idx / cols) - 1);
    for (let i = first; i < first + 24; i++) {
      const it = tsItemAt(e, i);
      if (!it) break;
      const card = bind === 'games' ? tsGameCard(o, colors, cw, cw / (o && Number(tlComp(o, 'game_card').cur.aspect) || 0.75), k, on && i === idx, it.title, '', undefined, it)
        : h('div', { class: 'ts-ph-card', style: `aspect-ratio:3/4;background:${s};${on && i === idx ? `outline:${3 * k}px solid ${a}` : ''}` });
      card.dataset.at = i;
      grid.append(card);
    }
    box.append(grid);
  } else if (bind === 'details') {
    box.append(h('div', { class: 'ts-ph-details', style: `gap:${16 * k}px` },
      h('div', { class: 'ts-ph-card', style: `width:${r.w * 0.32}px;aspect-ratio:3/4;background:${s}` }),
      h('div', { style: 'flex:1' },
        h('div', { class: 'ts-ph-label', style: `background:${colors.text};width:70%;height:${14 * k}px` }),
        h('div', { class: 'ts-ph-label', style: `background:${colors['text-secondary']};width:40%;height:${8 * k}px;margin-top:${10 * k}px` }),
        h('div', { class: 'ts-ph-card', style: `width:${120 * k}px;height:${30 * k}px;background:${a};margin-top:${20 * k}px` }))));
  } else {
    /* Start Game's save cards: popup's fill, corners and border, the
     * chosen one in the focus colour and width (SavesPage). */
    const p = o ? tlComp(o, 'popup').cur : {};
    const f = o ? tlComp(o, 'focus').cur : {};
    const rad = tsCornerPx(p.radius, o || {}, 12) * k;
    const pb = Number(p.border_w) || 0;
    const fw = (Number(f.width) || 3) * k;
    const fc = tsColor(f.color, colors) || a;
    for (let i = 0; i < 4; i++) {
      box.append(h('div', { class: 'ts-ph-card', style: `height:${Math.max(10, r.h / 5)}px;margin-bottom:${8 * k}px;border-radius:${rad}px;`
        + `background:${!(on && i === idx) ? (tsColor(p.fill, colors) || s) : (colors['focus-fill'] || s)};`
        + (!(on && i === idx) ? (pb ? `border:${pb * k}px solid ${tsColor(p.border, colors) || a};` : '') : `border:${fw}px solid ${fc};`) }));
    }
  }
  return box;
}

/* A Home list of the engine (any source but nuubOS's rows): its layout,
 * card size, spacing, focus and the card's own design, as the console
 * draws them (themelists.rs). u = screen px per theme unit, k = stage
 * px per screen px. */
const TS_SAMPLE = ['Adventure', 'Racing', 'Puzzle', 'Quest', 'Arcade', 'Classics', 'Platform', 'Legends', 'Rally', 'Space'];
function tsEngineContent(e, r, colors, k, u, o) {
  const box = h('div', { class: 'ts-content ts-engine' });
  const idx = tsIndex(e), on = tsLit(e);
  const lay = e.layout || 'carousel', W = r.w, H = r.h;
  const gap = (e.gap === undefined ? 12 : Number(e.gap)) * u;
  const vertical = e.direction === 'vertical';
  let cw, ch;
  if (lay === 'grid') { const c = Number(e.columns) || 4; cw = Math.max(24, (W - gap * (c - 1)) / c); ch = cw * 1.33; }
  else if (lay === 'list' || (lay === 'carousel' && vertical)) { cw = W; ch = 56 * u; }
  else if (lay === 'wheel') { cw = W * 0.6; ch = Math.max(24, H / 7); }
  else if (lay === 'hero') { cw = W; ch = H; }
  else { ch = H * 0.9; cw = ch * 0.75; }
  if (Array.isArray(e.item)) { cw = Number(e.item[0]) * u; ch = Number(e.item[1]) * u; }
  const zoom = Number(e.focus_scale) || (['carousel', 'shelf'].includes(lay) ? 1.06 : 1);
  const center = e.center === undefined ? ['wheel', 'hero'].includes(lay) : e.center;
  const cols = lay === 'grid' ? (Number(e.columns) || Math.max(1, Math.floor((W + gap) / (cw + gap)))) : 1;
  /* The card with the selection stays in view: in the middle, or the last
   * one that fits. */
  const fits = (full, size) => Math.max(1, Math.floor((full + gap) / (size + gap)));
  const across = lay === 'grid' ? fits(H, ch) : lay === 'list' || vertical ? fits(H, ch) : fits(W, cw);
  const focus = center ? 2 : lay === 'grid' ? idx - cols * Math.max(0, Math.floor(idx / cols) - across + 1) : Math.min(idx, across - 1);
  const n = lay === 'grid' ? cols * Math.ceil(H / (ch + gap) + 1) : 14 + focus;
  const gx = Math.max(0, (W - (cols * (cw + gap) - gap)) / 2);
  for (let i = 0; i < n; i++) {
    const d = i - focus;
    let x, y, op = 1;
    if (lay === 'grid') {
      x = gx + (i % cols) * (cw + gap); y = Math.floor(i / cols) * (ch + gap);
    } else if (lay === 'wheel') {
      const a = Math.max(-6, Math.min(6, d)) * 13 * Math.PI / 180;
      x = (W - cw) / 2 + (1 - Math.cos(a)) * W * 0.55; y = H / 2 - ch / 2 + d * (ch * 0.92 + gap);
      /* It fades out before the list's edge, never cut. */
      const edge = Math.min(y, H - y - ch);
      op = Math.min(Math.max(0, 1 - Math.abs(d) * 0.2), Math.max(0, Math.min(1, (edge + ch * 0.6) / (ch * 0.8))));
    } else if (lay === 'hero') { x = (W - cw) / 2 + d * W; y = (H - ch) / 2; }
    else if (lay === 'list' || vertical) {
      x = (W - cw) / 2; y = (center ? H / 2 - ch / 2 : 0) + d * (ch + gap);
    } else {
      x = (center ? W / 2 - cw / 2 : 8 * u) + d * (cw + gap); y = lay === 'shelf' ? H - ch : (H - ch) / 2;
    }
    if (x > W + cw || y > H + ch || x + cw < -cw || y + ch < -ch) continue;
    const it = tsItemAt(e, idx - focus + i);
    if (!it) continue;
    const here = i === focus, lit = here && on, z = here ? (on ? zoom : 1) : lay === 'wheel' ? Math.max(0.55, 1 - Math.abs(d) * 0.12) : lay === 'shelf' ? 0.86 : 1;
    if (lay === 'wheel' && Math.abs(d) > 5) continue;
    const card = h('div', { class: 'ts-ecard', data: { at: idx - focus + i }, style: `left:${(x - cw * (z - 1) / 2) * k}px;top:${(y - ch * (z - 1) * (lay === 'shelf' ? 1 : 0.5)) * k}px;width:${cw * z * k}px;height:${ch * z * k}px;opacity:${op}` });
    const t = Array.isArray(e.template) && e.template.length ? e.template : null;
    const rowsDown = lay === 'list' || lay === 'wheel' || (lay === 'carousel' && vertical);
    if (!t && rowsDown) {
      /* A list running down: a row in list_row's style, a small cover at
       * the left (none with covers off), the title (ThemeRowCard). */
      const row = tlComp(o, 'list_row').cur;
      const f = tlComp(o, 'focus').cur;
      const W2 = cw * z * k, H2 = ch * z * k, pad = Math.max(4 * u * k, H2 * 0.1), th = Math.max(8, H2 - 2 * pad);
      const ga = Number(tlComp(o, 'game_card').cur.aspect) || 0.75;
      const tw = e.covers === false ? 0 : th * ga;
      card.style.overflow = 'visible';
      card.style.alignItems = 'center';
      card.style.borderRadius = (row.variant === 'pill' ? H2 / 2 : tsCornerPx(row.radius, o, H2 * 0.16 / (u * k)) * u * k) + 'px';
      card.style.background = lit ? (tsColor(row.focus_fill, colors) || colors['focus-fill'] || colors.surface) : row.variant === 'flat' ? 'transparent' : (tsColor(row.fill, colors) || colors.surface);
      if (lit && e.ring !== false) card.style.boxShadow = `inset 0 0 0 ${(Number(f.width) || 3) * u * k}px ${tsColor(f.color, colors) || colors['accent-light'] || colors.accent}`;
      if (tw) card.append(h('div', { style: `position:absolute;left:${pad}px;top:${pad}px` }, tsGameCard(o, colors, tw, th, u * k, false, '', '', undefined, it)));
      card.append(h('span', { style: `position:absolute;left:${tw ? pad * 2 + tw : pad * 2.5}px;right:${pad}px;top:0;bottom:0;display:flex;align-items:center;padding:0;`
        + `color:${lit ? (tsColor(row.focus_text, colors) || colors.text) : (tsColor(row.text, colors) || colors.text)};font-size:${Math.max(9, Math.min(H2 * 0.36, (Number(row.size) || 17) * 1.25 * u * k))}px;font-weight:${Number(row.weight) || 600};${tsFam(row.font)}${row.uppercase ? 'text-transform:uppercase;' : ''}`,
      text: it.title }));
    } else if (!t && e.covers === false) {
      card.style.background = lit ? (colors['focus-fill'] || colors.surface) : colors.surface;
      card.style.borderRadius = 10 * u * k + 'px';
      card.style.alignItems = 'center';
      card.style.justifyContent = 'center';
      card.append(h('span', { style: `color:${colors.text};font-size:${Math.max(9, Math.min(cw * z * k * 0.12, 22 * u * k))}px;white-space:normal;text-align:center`, text: it.title }));
      if (lit && e.ring !== false) card.style.boxShadow = `inset 0 0 0 ${3 * u * k}px ${colors['accent-light'] || colors.accent}`;
    } else if (!t) {
      /* No design of its own: nuubOS's game card in game_card's style. */
      card.style.overflow = 'visible';
      card.append(tsGameCard(o, colors, cw * z * k, ch * z * k, u * k, lit, it.title, '', e.ring, it));
    } else {
      const sx = cw * z * k / Number((e.item || [120])[0]), sy = ch * z * k / Number((e.item || [0, 160])[1]);
      const pv = (v, full, sc) => (typeof v === 'string' && /%$/.test(v) ? parseFloat(v) / 100 * full : Number(v || 0) * sc);
      for (const te of t) {
        if (te.hidden) continue;
        if (te.visible_when === 'focused' && !lit) continue;
        if (te.visible_when === 'unfocused' && lit) continue;
        const pw = cw * z * k, ph = ch * z * k;
        const n2 = h('div', { class: 'ts-epiece', style: `left:${pv(te.pos && te.pos[0], pw, sx)}px;top:${pv(te.pos && te.pos[1], ph, sy)}px;width:${pv(te.size && te.size[0], pw, sx)}px;height:${pv(te.size && te.size[1], ph, sy)}px;opacity:${te.opacity === undefined ? 1 : te.opacity}` });
        const rad = (Number(te.radius) || 0) * sy + 'px';
        if (te.kind === 'cover') { n2.style.background = `radial-gradient(${te.fit === 'stretch' ? 'ellipse 22% 30%' : 'circle 22%'} at 50% 42%, ${colors.text}aa 98%, transparent 100%), linear-gradient(160deg, ${colors.accent}55, ${colors.surface})`; n2.style.borderRadius = rad; if (Number(te.border_w)) n2.style.boxShadow = `inset 0 0 0 ${Number(te.border_w) * sy}px ${tsColor(te.border, colors) || colors.accent}`; }
        if (te.kind === 'cover' && (it.cover || it.tile)) {
          const p = tsItemArt(it, parseFloat(n2.style.width) || 60, parseFloat(n2.style.height) || 60);
          p.style.borderRadius = rad;
          p.style.objectFit = { contain: 'contain', stretch: 'fill' }[te.fit] || 'cover';
          n2.style.background = '';
          n2.append(p);
        }
        if (te.kind === 'rect') tsPaintRect(n2, te, colors, sy);
        if (te.kind === 'image' && te.image) n2.append(h('img', { src: img(THEMES_EDIT + '/' + TS.id + '/' + te.image, 300), alt: '', draggable: 'false', style: `width:100%;height:100%;object-fit:${{ cover: 'cover', stretch: 'fill' }[te.fit] || 'contain'};border-radius:${(Number(te.radius) || 0) * sy}px` }));
        if (te.kind === 'text') {
          const txt = tsItemWords(it, te.bind) ? tsItemWords(it, te.bind) : te.bind ? T((TS_ITEM_BINDS.find(([b]) => b === te.bind) || ['', 'ts_text'])[1]) : te.text || '';
          n2.style.display = 'flex'; n2.style.alignItems = { top: 'flex-start', bottom: 'flex-end' }[te.valign] || 'center';
          n2.append(h('span', { style: `color:${tsColor(te.color, colors) || colors.text};font-size:${(Number(te.font_size) || 16) * sy}px;font-weight:${te.weight || 700};text-align:${te.align || 'left'};width:100%;${te.uppercase ? 'text-transform:uppercase;' : ''}${tsFam(te.font)}${tsWordsCss(te, colors, (Number(te.font_size) || 16) * sy, sy)}`, text: txt }));
        }
        card.append(n2);
      }
    }
    if (lit && e.ring !== false && t) {
      const f = o ? tlComp(o, 'focus').cur : {};
      const fw = (Number(f.width) || 3) * u * k;
      card.style.outline = `${fw}px solid ${tsColor(f.color, colors) || colors['accent-light'] || colors.accent}`;
      card.style.outlineOffset = f.variant === 'border' ? `${-fw}px` : '0';
    }
    box.append(card);
  }
  return box;
}

/* A rect in its shape on the canvas or in a card: fill or gradient,
 * corners, outline, shadow in its colour. u = px per theme unit. */
function tsPaintRect(node, e, colors, uk) {
  const fill = tsColor(e.fill, colors) || colors.surface;
  const fill2 = tsColor(e.fill2, colors) || fill;
  const grad = { down: 180, across: 90, diagonal: 135 }[e.gradient];
  const bw = (Number(e.border_w) || 0) * uk;
  const stroke = tsColor(e.border, colors);
  const shadow = Number(e.shadow) ? `drop-shadow(0 ${Number(e.shadow) / 3 * uk}px ${Number(e.shadow) * uk / 2}px ${tsColor(e.shadow_color, colors) || '#00000088'})` : '';
  if (!e.shape || e.shape === 'rect') {
    node.style.background = grad ? `linear-gradient(${grad}deg, ${fill}, ${fill2})` : fill;
    node.style.borderRadius = (Number(e.radius) || 0) * uk + 'px';
    if (bw && stroke) node.style.boxShadow = `inset 0 0 0 ${bw}px ${stroke}`;
  } else if (e.shape === 'line') {
    node.style.background = 'transparent';
    node.style.display = 'flex';
    node.style.alignItems = 'center';
    node.append(h('i', { class: 'ts-line', style: `height:${Math.max(1, bw)}px;background:${grad ? `linear-gradient(90deg, ${fill}, ${fill2})` : fill}` }));
  } else {
    node.style.background = 'transparent';
    node.append(tsShapeSvg(e.shape, fill, stroke, bw, fill2, e.gradient));
  }
  if (shadow) node.style.filter = shadow;
}

function tsElementNode(o, e, r, colors, k, sample) {
  const node = h('div', { class: 'ts-el ts-' + e.kind, style: `left:${r.x * k}px;top:${r.y * k}px;width:${r.w * k}px;height:${r.h * k}px;transform:rotate(${Number(e.rot) || 0}deg)` });
  const ink = tsColor(e.color, colors) || colors.text;
  const fs = (Number(e.font_size) || 16) * (TS_CLASSES[TS.cls][1] / 480) * k;
  const uk = (TS_CLASSES[TS.cls][1] / 480) * k;
  if (e.opacity !== undefined) node.style.opacity = Number(e.opacity);
  if (e.kind === 'rect') {
    tsPaintRect(node, e, colors, uk);
  } else if (e.kind === 'image' || e.kind === 'logo') {
    if (e.image) node.append(h('img', { src: img(THEMES_EDIT + '/' + TS.id + '/' + e.image, 600), draggable: 'false', alt: '', style: `object-fit:${{ cover: 'cover', stretch: 'fill' }[e.fit] || 'contain'}` }));
    else node.append(icon('image'));
    if (Number(e.radius)) node.style.borderRadius = Number(e.radius) * uk + 'px';
  } else if (e.kind === 'cover' || e.kind === 'backdrop') {
    /* A sample picture filling the box as the console would: a 3:4 cover
     * (contain: whole, centred), the backdrop across the box. */
    const whole = e.kind === 'backdrop' ? e.fit !== 'contain' : e.fit === 'cover' || e.fit === 'stretch';
    const a = e.kind === 'backdrop' ? 16 / 9 : 0.75;
    const bw = r.w * k, bh = r.h * k;
    const [pw, ph] = whole ? [bw, bh] : bw / bh > a ? [bh * a, bh] : [bw, bw / a];
    const cbw = e.kind === 'cover' ? (Number(e.border_w) || 0) * uk : 0;
    node.style.justifyContent = 'center';
    const own = tsGameNow();
    if (e.kind === 'cover' && own.cover) {
      node.append(h('img', { class: 'ts-sample', src: img(own.cover, 480), alt: '', draggable: 'false',
        style: `width:100%;height:100%;object-fit:${{ cover: 'cover', stretch: 'fill' }[e.fit] || 'contain'};border-radius:${(Number(e.radius) || 0) * uk}px;`
          + (cbw ? `box-sizing:border-box;border:${cbw}px solid ${tsColor(e.border, colors) || colors.accent};` : '') }));
    } else node.append(h('i', { class: 'ts-sample', style: `width:${pw}px;height:${ph}px;border-radius:${(Number(e.radius) || 0) * uk}px;`
      /* A round sun: kept round when the picture keeps its shape, an
       * ellipse when it is stretched. */
      + `background:radial-gradient(${e.fit === 'stretch' ? 'ellipse 22% 30%' : `circle ${Math.min(pw, ph) * 0.22}px`} at 50% 42%, ${colors.text}cc 98%, transparent 100%), linear-gradient(160deg, ${colors.accent}, ${colors.surface} 70%);`
      + (cbw ? `box-shadow:inset 0 0 0 ${cbw}px ${tsColor(e.border, colors) || colors.accent};` : '') }));
  } else if (e.kind === 'caption') {
    node.style.justifyContent = { center: 'center', right: 'flex-end' }[e.align] || 'flex-start';
    node.append(h('span', { style: `color:${ink};font-size:${fs}px;font-weight:${e.weight || 400};${e.uppercase ? 'text-transform:uppercase;' : ''}${tsFam(e.font)}${tsWordsCss(e, colors, fs, uk)}`, text: C(142, 'Play') }));
  } else if (e.kind === 'text' || e.kind === 'clock') {
    node.style.alignItems = { top: 'flex-start', bottom: 'flex-end' }[e.valign] || 'center';
    node.style.justifyContent = { center: 'center', right: 'flex-end' }[e.align] || 'flex-start';
    node.append(h('span', { style: `color:${ink};font-size:${fs}px;${e.uppercase ? 'text-transform:uppercase;' : ''}${e.weight ? 'font-weight:' + e.weight + ';' : ''}${tsFam(e.font)}${tsWordsCss(e, colors, fs, uk)}`, text: e.kind === 'clock' ? '12:34' : e.bind === 'user.name' ? 'Player' : tsBindWords(e.bind) ? tsBindWords(e.bind) : e.bind ? (tsKindOf(e) || { label: () => e.bind }).label() : e.text || '' }));
  } else if (e.kind === 'list') {
    const engine = (TS.page === 'home' && e.bind && e.bind !== 'rows') || tsLibEngine(e);
    node.append(engine ? tsEngineContent(e, r, colors, k, TS_CLASSES[TS.cls][1] / 480, o)
      : tsContent(e.bind, { w: r.w * k, h: r.h * k }, colors, k * (TS_CLASSES[TS.cls][1] / 480), o, e));
    if (!sample) node.append(h('span', { class: 'ts-tag', text: tsListName(e) }));
  } else if (e.kind === 'save_preview') {
    node.append(h('div', { class: 'ts-content', style: `background:#000;border-radius:inherit;display:flex;align-items:flex-end;padding:6%;color:#fff;font-size:${Math.max(9, 18 * k)}px;font-weight:700` },
      h('span', { text: T('tl_p_save_preview') })));
  } else if (e.kind === 'actions' || e.kind === 'chips') {
    /* nuubOS's buttons / badges at the part's size, across or down. */
    const u = (TS_CLASSES[TS.cls][1] / 480) * k * (Number(e.font_size) || 16) / 16;
    const down = e.kind === 'actions' && e.direction === 'vertical';
    const wrap = h('div', { class: 'ts-pills', style: `flex-direction:${down ? 'column' : 'row'};gap:${(e.gap === undefined ? 10 : Number(e.gap)) * u}px;justify-content:${{ center: 'center', right: 'flex-end' }[e.align] || 'flex-start'}` });
    const n = e.kind === 'actions' ? 5 : 2;
    /* Actions follow the button component (HomeActionButton), the focused
     * one in focus_fill and the focus ring; chips the chip component. */
    const b = tlComp(o, 'button').cur;
    const f = tlComp(o, 'focus').cur;
    /* Chips: the element's own fill, words, outline, corners (none =
     * pills), weight, font (home.slint DetailChipView). */
    const uk0 = (TS_CLASSES[TS.cls][1] / 480) * k;
    for (let i = 0; i < n; i++) {
      const hh = (e.kind === 'actions' ? 42 : 26) * u;
      const wide = e.kind === 'chips' || i === 0 || e.labels;
      const act = e.kind === 'actions', lit = act && i === tsIndex(e);
      const rad = act ? (b.radius === undefined ? hh / 2 : tsCornerPx(b.radius, o, hh / 2 / u) * u) : e.radius === undefined ? hh / 2 : Math.min(hh / 2, Number(e.radius) * uk0);
      const fill = act ? (lit ? (tsColor(b.focus_fill, colors) || colors.accent) : (tsColor(b.fill, colors) || colors.surface)) : (tsColor(e.fill, colors) || colors.surface);
      const ink = act ? (lit ? (tsColor(b.focus_text, colors) || colors['accent-text'] || '#000') : (tsColor(b.text, colors) || colors.text)) : (tsColor(e.color, colors) || colors.text);
      const bw = act ? Number(b.border_w) || 0 : 0;
      const chipCss = act ? '' : `font-size:${13 * u}px;font-weight:${Number(e.weight) || 500};${tsFam(e.font)}${e.uppercase ? 'text-transform:uppercase;' : ''}`
        + (Number(e.border_w) ? `box-shadow:inset 0 0 0 ${Number(e.border_w) * uk0}px ${tsColor(e.border, colors) || colors.accent};` : '');
      const sh = act ? Number(b.shadow) || 0 : 0;
      const fw = (Number(f.width) || 3) * u;
      const ring = lit && (f.color || f.width || f.variant) ? `outline:${fw}px solid ${tsColor(f.color, colors) || colors['accent-light'] || colors.accent};outline-offset:${f.variant === 'border' ? -fw : 0}px;` : '';
      const own = tsGameNow();
      const word = wide && act ? (i === 0 ? C(142, 'Play') : T('tl_p_button')) : act ? '' : [own.year || '1998', own.players || '1–4'][i];
      wrap.append(h('i', { data: { at: i }, style: `height:${hh}px;flex:none;display:grid;place-items:center;font-style:normal;overflow:hidden;white-space:nowrap;`
        + `width:${down && e.labels ? '100%' : act ? (wide ? hh * 3 : hh) + 'px' : 'auto;padding:0 ' + 11 * u + 'px'};border-radius:${rad}px;background:${fill};color:${ink};`
        + `font-size:${(Number(b.size) || 16) * u * 0.85}px;font-weight:${Number(b.weight) || 600};${act ? tsFam(b.font) : ''}${b.uppercase && act ? 'text-transform:uppercase;' : ''}`
        + (bw ? `box-shadow:inset 0 0 0 ${bw * u}px ${tsColor(b.border, colors) || colors.accent}${sh ? `, 0 ${sh / 2 * u}px ${sh * u}px rgba(0,0,0,.5)` : ''};` : sh ? `box-shadow:0 ${sh / 2 * u}px ${sh * u}px rgba(0,0,0,.5);` : '') + ring + chipCss,
      text: word }));
    }
    node.append(wrap);
  } else if (e.kind === 'description') {
    const fs2 = (Number(e.font_size) || 14) * (TS_CLASSES[TS.cls][1] / 480) * k;
    /* A sample text in the element's colour, size, font, spacing and
     * alignment (home.slint's description). */
    node.append(h('div', { class: 'ts-desc', style: `color:${tsColor(e.color, colors) || colors['text-secondary']};font-size:${fs2}px;line-height:1.35;`
      + `font-weight:${Number(e.weight) || 400};text-align:${e.align || 'left'};${tsFam(e.font)}${e.uppercase ? 'text-transform:uppercase;' : ''}`
      + `${Number(e.letter_spacing) ? `letter-spacing:${Number(e.letter_spacing) * (TS_CLASSES[TS.cls][1] / 480) * k}px;` : ''}`, text: T('ts_desc_sample') }));
  } else if (e.kind === 'hint' || e.kind === 'user' || e.kind === 'battery_percent' || e.kind === 'battery') {
    /* A hint / the user's name / the battery: its words in the element's
     * style, else the bar's (bottom_bar / top_bar keys). */
    const bar = tlComp(o, e.kind === 'hint' ? 'bottom_bar' : 'top_bar').cur;
    const wc = tsColor(e.color, colors) || tsColor(bar.text, colors) || (e.kind === 'hint' ? colors['text-secondary'] : colors.text);
    /* Their own size grows with the screen; nuubOS's (and the bar's) is
     * the same on every screen, like the keys and icons. */
    const size = Number(e.font_size) ? Number(e.font_size) * uk : (Number(bar.size) || (e.kind === 'hint' ? 16 : e.kind === 'user' ? 19 : 18)) * k;
    const st = `color:${wc};font-size:${size}px;font-weight:${e.weight || bar.weight || (e.kind.startsWith('battery') ? 700 : 500)};`
      + `${e.uppercase || bar.uppercase ? 'text-transform:uppercase;' : ''}${tsFam(e.font || bar.font)}white-space:nowrap`;
    /* What it shows (show): a hint both by default, the battery its icon,
     * the user picture and name (home.slint TopBarItem). */
    const show = e.kind === 'hint' ? (e.show || bar.show || 'both') : e.kind === 'battery_percent' ? 'label'
      : e.kind === 'battery' ? (e.show || 'icon') : (e.show || 'both');
    const iconInk = tsColor(e.color, colors) || tsColor(bar.text, colors) || colors.text;
    const own = e.icon ? h('img', { src: img(THEMES_EDIT + '/' + TS.id + '/' + e.icon, 120), alt: '', draggable: 'false', style: `width:${28 * k}px;height:${28 * k}px;object-fit:contain` }) : null;
    node.classList.add('ts-words');
    node.style.gap = (e.kind === 'user' ? 10 : e.kind === 'hint' ? 8 : 4) * k + 'px';
    node.style.justifyContent = { center: 'center', right: 'flex-end' }[e.align] || 'flex-start';
    if (e.kind === 'user' && show !== 'label') node.append(own || h('i', { class: 'ts-avatar', style: `width:${28 * k}px;height:${28 * k}px;background:${colors.accent}` }));
    if (e.kind === 'battery' && show !== 'label') node.append(own || h('span', { class: 'ts-batt', style: `color:${iconInk};width:${28 * k}px;height:${22 * k}px` }, icon('battery-three-quarters')));
    if (e.kind === 'hint' && show !== 'label') node.append(tsKey(e.bind || 'confirm', colors, k));
    if (show !== 'icon') node.append(h('span', { style: st, text: e.kind === 'user' ? 'Player' : e.kind.startsWith('battery') ? '87%' : tsHintWord(e.bind || 'confirm') }));
  } else {
    /* Bar items, hints, the cover: drawn by the console, a labelled
     * placeholder here. */
    const x = tsKindOf(e);
    node.classList.add('ts-piece');
    if (TS_BAR_KINDS.includes(e.kind)) node.classList.add('real');
    if (TS_BAR_KINDS.includes(e.kind)) node.style.justifyContent = { center: 'center', right: 'flex-end' }[e.align] || 'flex-start';
    /* An icon of the bar in the element's colour, else the bar's
     * (home.slint TopBarItem icon-ink). */
    node.style.color = TS_BAR_KINDS.includes(e.kind) ? (tsColor(e.color, colors) || tsColor(tlComp(o, 'top_bar').cur.text, colors) || colors.text) : colors.text;
    if (e.icon && TS_BAR_KINDS.includes(e.kind)) {
      node.append(h('img', { src: img(THEMES_EDIT + '/' + TS.id + '/' + e.icon, 120), alt: '', draggable: 'false', style: `width:${26 * k}px;height:${26 * k}px;object-fit:contain` }));
    } else {
      const ic = icon(x ? x.icon : 'layer-group');
      if (TS_BAR_KINDS.includes(e.kind)) { ic.style.width = ic.style.height = 23 * k + 'px'; }
      node.append(ic,
        /* These three are icons on the console too. */
        ['controllers', 'audio', 'wifi'].includes(e.kind) ? '' : h('span', { text: e.kind === 'hint' ? tlWord(e.bind || 'confirm') : x ? x.label() : e.kind }));
    }
  }
  return node;
}

/* The key of a button hint, in nuubOS's shapes and sizes (home.slint
 * FaceButtonHint, StartActionHint, MenuActionHint). */
const TS_KEYS = { find: ['SELECT', 58], settings: ['START', 50], menu: ['H', 26] };
function tsKey(bind, colors, k) {
  const chip = TS_KEYS[bind];
  if (chip) return h('i', { class: 'ts-chip', style: `width:${chip[1] * k}px;height:${26 * k}px;border-radius:${8 * k}px;font-size:${(bind === 'menu' ? 16 : 11) * k}px;color:${colors.text};background:color-mix(in srgb, ${colors.text} 18%, ${colors.background})`, text: chip[0] });
  const lit = { details: 0, confirm: 1, back: 2 }[bind];
  return h('i', { class: 'ts-face', style: `width:${28 * k}px;height:${28 * k}px` },
    ...[[10, 1], [19, 10], [10, 19], [1, 10]].map(([x, y], i) => h('b', { style: `left:${x * k}px;top:${y * k}px;width:${8 * k}px;height:${8 * k}px;`
      + (i === lit ? `background:${colors.accent}` : `border:${Math.max(1, k)}px solid ${colors['text-disabled'] || colors['text-secondary']};opacity:.7`) })));
}
/* Its word as the console writes it: Play on a game, Open on the rest. */
function tsHintWord(bind) {
  if (bind !== 'confirm' || (TS.page !== 'home' && TS.page !== 'game_list')) return tlWord(bind);
  const it = tsFocusItem();
  return !it || it.id || TS.page === 'game_list' ? C(413, 'Play') : C(414, 'Open');
}

/* A text's box options as CSS: several lines, letter spacing, the
 * shadow behind the words. */
function tsWordsCss(e, colors, fs, uk) {
  const sh = tsColor(e.text_shadow, colors);
  const d = Math.max(1, fs * 0.07);
  return (e.wrap ? 'white-space:normal;max-height:100%;' : '')
    + (Number(e.letter_spacing) ? `letter-spacing:${Number(e.letter_spacing) * uk}px;` : '')
    + (sh ? `text-shadow:${d}px ${d}px 0 ${sh};` : '')
    + (e.align ? `text-align:${e.align};` : '');
}

/* nuubOS's own bars with what they hold (the component's left, center and
 * right, else nuubOS's), in the bar's colour and size: not elements, so
 * they let the pointer through. */
const TS_OWN_BARS = {
  top_bar: { left: ['user'], center: ['clock'], right: ['controllers', 'audio', 'wifi', 'battery'] },
  home: { left: ['confirm', 'details'], center: [], right: ['find', 'settings', 'menu'] },
  game_list: { left: ['confirm', 'details', 'back'], center: [], right: ['find', 'menu'] },
  game_details: { left: ['confirm', 'back'], center: [], right: ['menu'] },
  start_game: { left: ['confirm', 'back'], center: [], right: ['menu'] },
};
function tsChrome(colors, W, H, k, o) {
  /* 50 and 52 px on every screen (home.slint). */
  const bar = (name, top, height) => {
    const c = tlComp(o, name).cur;
    /* default = the background with a rule under it; minimal = nothing. */
    const css = c.variant === 'minimal' ? 'background:transparent;'
      : name === 'top_bar' ? `background:${colors.background};border-bottom:1px solid ${colors.surface};` : `background:${colors.background}cc;border-top:1px solid ${colors.surface};`;
    const own = ['left', 'center', 'right'].some((z) => Array.isArray(c[z]));
    const zones = own ? c : TS_OWN_BARS[name === 'top_bar' ? name : TS.page] || TS_OWN_BARS.home;
    const it = (x) => {
      const e = x === 'clock' ? { kind: 'clock', font_size: Number(c.size) || 20, weight: c.weight || 600, color: c.text || 'text', font: c.font }
        : TS_BAR_KINDS.includes(x) ? { kind: x, ...(x === 'battery' && !list(zones.right).includes('battery_percent') ? { show: 'both' } : {}) } : { kind: 'hint', bind: x };
      const n = tsElementNode(o, e, { x: 0, y: 0, w: 0, h: 0 }, colors, k, true);
      Object.assign(n.style, { position: 'static', width: 'auto', height: 'auto', flex: 'none' });
      return n;
    };
    return h('div', { class: 'ts-bar', style: `top:${top * k}px;height:${height * k}px;padding:0 ${18 * k}px;${css}` },
      ...['left', 'center', 'right'].map((z) => h('div', { class: 'ts-barzone ' + z, style: `gap:${(name === 'top_bar' ? 12 : 16) * k}px` }, ...list(zones[z]).map(it))));
  };
  return [bar('top_bar', 0, 50), bar('bottom_bar', H - 52, 52)];
}

function tsDraw(stage, cls, k, interactive) {
  const o = tsVDoc();
  const colors = tsColors(o);
  const [W, H] = TS_CLASSES[cls];
  stage.style.width = W * k + 'px';
  stage.style.height = H * k + 'px';
  stage.style.background = tsBackground(o, colors);
  stage.replaceChildren();
  const { els } = tsScreen(o, TS.page);
  const free = els.some(tsEssential);
  if (!free) {
    const r = { x: 0, y: 40 * H / 480, w: W, h: H - 84 * H / 480 };
    const n = tsElementNode(o, { kind: 'list', bind: TS_PAGES.find((p) => p.id === TS.page).bind }, r, colors, k, true);
    n.classList.add('ts-native');
    stage.append(n);
  }
  const saved = TS.cls;
  TS.cls = cls;
  const rects = [];
  for (const e0 of els) {
    const e = tsMerged(o, e0, cls);
    const r = tsRect(e, W, H);
    /* Hidden: left out of the pictures, a ghost on the canvas so it can
     * still be picked and shown again. */
    if (e.hidden && !interactive) continue;
    rects.push({ id: e0.id, r });
    const node = tsElementNode(o, e, r, colors, k, !interactive);
    if (e.hidden) node.classList.add('ts-hidden');
    if (interactive) {
      node.dataset.id = e0.id;
      if (tsSelIds().includes(e0.id)) node.classList.add('sel');
      if (tsLocked(e0.id)) node.classList.add('locked');
      if (o.overrides && o.overrides[cls] && o.overrides[cls][e0.id]) node.classList.add('ov');
    }
    stage.append(node);
  }
  const own = o.screens && o.screens[TS.page] && o.screens[TS.page].bars === 'theme';
  if (!own) stage.append(...tsChrome(colors, W, H, k, o));
  TS.cls = saved;
  /* The bars as guides (the user 2026-12-24, "guide visive"): the bands
   * where nuubOS puts its top and bottom bar; the format stays free, the
   * pieces snap to them. */
  const bands = own && TS_BAND_PAGES.includes(TS.page) ? TS_BANDS(H) : [];
  if (interactive) for (const b of bands) {
    stage.append(h('div', { class: 'ts-band', style: `top:${b.y * k}px;height:${b.h * k}px` }, h('span', { text: T(b.key) })));
  }
  return { rects, W, H, free, bands };
}

/* Drag and resize with snapping (grid 4, screen edges/centre, other
 * elements' edges/centres), guides drawn while moving. */
function tsInteract(stage, info, k) {
  let drag = null;
  const guides = h('div', { class: 'ts-guides' });
  stage.append(guides);
  const snaps = (skip) => {
    const xs = [0, info.W / 2, info.W], ys = [0, info.H / 2, info.H];
    for (const b of info.bands || []) ys.push(b.y, b.y + b.h / 2, b.y + b.h);
    for (const { id, r } of info.rects) {
      if (id === skip) continue;
      xs.push(r.x, r.x + r.w / 2, r.x + r.w);
      ys.push(r.y, r.y + r.h / 2, r.y + r.h);
    }
    return { xs, ys };
  };
  const snap1 = (v, list, shown) => {
    let best = null;
    for (const s of list) if (Math.abs(s - v) * k <= SNAP && (best === null || Math.abs(s - v) < Math.abs(best - v))) best = s;
    if (best !== null) { shown.push(best); return best; }
    return Math.round(v / 4) * 4;
  };
  const showGuides = (gx, gy) => {
    guides.replaceChildren(
      ...gx.map((x) => h('i', { class: 'v', style: `left:${x * k}px` })),
      ...gy.map((y) => h('i', { class: 'hz', style: `top:${y * k}px` })));
  };
  stage.addEventListener('contextmenu', (ev) => { drag = null; guides.replaceChildren(); stage.classList.remove('moving'); tsMenu(ev); });
  stage.addEventListener('pointerdown', (ev) => {
    if (TS.play) { ev.preventDefault(); stage.focus({ preventScroll: true }); tsPlayPoint(ev); return; }
    if (ev.button > 0) return;
    const handle = ev.target.closest('.ts-h');
    const el = ev.target.closest('.ts-el[data-id]');
    if (!el && !handle) { tsSelect(null); TL.part = null; tsPaint(); return; }
    TL.part = null;
    if (!handle && (ev.shiftKey || ev.ctrlKey || ev.metaKey)) { ev.preventDefault(); tsSelect(el.dataset.id, true); tsPaint(); return; }
    const id = handle ? TS.sel : el.dataset.id;
    const start = info.rects.find((x) => x.id === id);
    if (!start) return;
    /* A new selection is shown in place: repainting now would replace
     * the stage under the pointer. The panels follow at the end. */
    const group = !handle && tsSelIds().length > 1 && tsSelIds().includes(id) ? tsSelIds().filter((x) => x !== id) : [];
    const changed = TS.sel !== id;
    if (changed && group.length) TS.sel = id;
    else if (changed) {
      tsSelect(id);
      stage.querySelectorAll('.ts-el.sel').forEach((n) => n.classList.remove('sel'));
      if (el) el.classList.add('sel');
      tsHandles(stage, start.r, k);
    }
    drag = { id, mode: handle ? handle.dataset.h : 'move', x0: ev.clientX, y0: ev.clientY, r0: { ...start.r }, r: { ...start.r }, moved: false, changed, group: group.map((g) => info.rects.find((x) => x.id === g)).filter(Boolean) };
    stage.setPointerCapture(ev.pointerId);
    ev.preventDefault();
  });
  stage.addEventListener('pointermove', (ev) => {
    if (!drag) return;
    const dx = (ev.clientX - drag.x0) / k, dy = (ev.clientY - drag.y0) / k;
    if (!drag.moved && Math.abs(dx) + Math.abs(dy) < 2 / k) return;
    drag.moved = true;
    stage.classList.add('moving');
    const r = { ...drag.r0 };
    const { xs, ys } = snaps(drag.id);
    const gx = [], gy = [];
    if (drag.mode === 'move') {
      r.x += dx; r.y += dy;
      const cands = [[r.x, 0], [r.x + r.w / 2, r.w / 2], [r.x + r.w, r.w]];
      let sx = null;
      for (const [v, off] of cands) { const t = []; const s = snap1(v, xs, t); if (t.length) { sx = s - off; gx.push(...t); break; } }
      r.x = sx !== null ? sx : Math.round(r.x / 4) * 4;
      const candy = [[r.y, 0], [r.y + r.h / 2, r.h / 2], [r.y + r.h, r.h]];
      let sy = null;
      for (const [v, off] of candy) { const t = []; const s = snap1(v, ys, t); if (t.length) { sy = s - off; gy.push(...t); break; } }
      r.y = sy !== null ? sy : Math.round(r.y / 4) * 4;
    } else {
      const m = drag.mode;
      if (m.includes('e')) r.w = Math.max(8, snap1(drag.r0.x + drag.r0.w + dx, xs, gx) - r.x);
      if (m.includes('s')) r.h = Math.max(8, snap1(drag.r0.y + drag.r0.h + dy, ys, gy) - r.y);
      if (m.includes('w')) { const nx = Math.min(drag.r0.x + drag.r0.w - 8, snap1(drag.r0.x + dx, xs, gx)); r.w = drag.r0.x + drag.r0.w - nx; r.x = nx; }
      if (m.includes('n')) { const ny = Math.min(drag.r0.y + drag.r0.h - 8, snap1(drag.r0.y + dy, ys, gy)); r.h = drag.r0.y + drag.r0.h - ny; r.y = ny; }
    }
    drag.r = r;
    showGuides(gx, gy);
    const node = stage.querySelector(`.ts-el[data-id="${CSS.escape(drag.id)}"]`);
    if (node) Object.assign(node.style, { left: r.x * k + 'px', top: r.y * k + 'px', width: r.w * k + 'px', height: r.h * k + 'px' });
    for (const g of drag.group) {
      const n = stage.querySelector(`.ts-el[data-id="${CSS.escape(g.id)}"]`);
      if (n) Object.assign(n.style, { left: (g.r.x + r.x - drag.r0.x) * k + 'px', top: (g.r.y + r.y - drag.r0.y) * k + 'px' });
    }
    if (!drag.group.length) tsHandles(stage, r, k);
  });
  const end = () => {
    if (!drag) return;
    const d = drag;
    drag = null;
    guides.replaceChildren();
    stage.classList.remove('moving');
    if (!d.moved && d.mode === 'move' && !d.group.length && tsTapped(d.id)) return;
    if (d.moved) tsCommitRects([[d.id, d.r], ...d.group.map((g) => [g.id, { ...g.r, x: g.r.x + d.r.x - d.r0.x, y: g.r.y + d.r.y - d.r0.y }])]);
    else if (d.group.length) { tsSelect(d.id); tsPaint(); }
    else if (d.changed) tsPaint();
  };
  stage.addEventListener('pointerup', end);
  stage.addEventListener('pointercancel', end);
}

function tsCommitRect(id, r) { tsCommitRects([[id, r]]); }

function tsHandles(stage, r, k) {
  stage.querySelectorAll('.ts-h').forEach((n) => n.remove());
  const pts = { nw: [0, 0], n: [0.5, 0], ne: [1, 0], e: [1, 0.5], se: [1, 1], s: [0.5, 1], sw: [0, 1], w: [0, 0.5] };
  for (const [name, [fx, fy]] of Object.entries(pts)) {
    stage.append(h('i', { class: 'ts-h ' + name, data: { h: name }, style: `left:${(r.x + fx * r.w) * k}px;top:${(r.y + fy * r.h) * k}px` }));
  }
}

/* ------------------------------------------------------------ panels */

function tsField(label, value, onSet, o2 = {}) {
  const input = h('input', { type: o2.type || 'number', value: value === undefined ? '' : value, step: o2.step || '1', min: o2.min, max: o2.max, 'aria-label': label, data: { key: 'ts-f-' + label } });
  input.addEventListener('change', () => onSet(o2.type === 'text' ? input.value : Number(input.value)));
  return h('label', { class: 'ts-field' }, h('span', { text: label }), input);
}

/* A colour: automatic (nothing set: nuubOS's or the page's choice), one
 * of the theme's own, or any. auto false: this one always has a value. */
function tsSwatch(label, value, colors, onSet, auto = true) {
  const set = value !== undefined && value !== null && value !== '';
  const known = tsColor(value, colors);
  const input = h('input', { type: 'color', class: known ? '' : 'unset', value: (known || '#808080').slice(0, 7), 'aria-label': label });
  input.addEventListener('change', () => onSet(input.value));
  const tokens = ['accent', 'surface', 'background', 'text'].map((t) => h('button', {
    class: 'ts-tok' + (value === t ? ' on' : ''), type: 'button', title: tsTokenName(t), 'aria-label': tsTokenName(t), style: `background:${colors[t]}`,
    on: { click: () => onSet(t) },
  }));
  return h('div', { class: 'ts-swatch' }, h('span', { text: label }), h('div', { class: 'ts-tokens' },
    auto ? h('button', { type: 'button', class: 'ts-tok auto' + (set ? '' : ' on'), title: C(122, 'Automatic'), 'aria-label': C(122, 'Automatic'), text: 'A', on: { click: () => onSet(undefined) } }) : null,
    ...tokens, input));
}

/* The theme's colours by name (theme.json's words stay in the code view). */
const TS_TOKEN_NAMES = {
  accent: 'te_accent', 'accent-light': ['te_accent', 2], 'accent-muted': ['te_accent', 3], 'accent-text': 'tk_accent_text',
  'focus-fill': 'te_focus_fill', text: 'te_text', 'text-secondary': ['te_text', 2], 'text-dim': ['te_text', 3], 'text-faint': ['te_text', 4],
  'text-disabled': ['te_text', 5], background: 'te_background', surface: 'te_panels', border: 'te_border', 'border-soft': ['te_border', 2],
  warning: 'tk_warning', success: 'tk_success', danger: 'tl_s_error', notice: 'tk_notice', dimmed: 'tk_dimmed', 'avatar-fill': 'tl_avatar',
};
function tsTokenName(t) {
  const n = TS_TOKEN_NAMES[t];
  return Array.isArray(n) ? T(n[0]) + ' ' + n[1] : n ? T(n) : t;
}

/* value undefined = automatic: said in words, the knob at `at`. */
function tsSlider(label, value, min, max, onSet, at) {
  const auto = value === undefined;
  const out = h('b', { text: auto ? C(122, 'Automatic') : String(value) });
  const input = h('input', { type: 'range', min, max, value: auto ? (at === undefined ? min : at) : value, 'aria-label': label, 'aria-valuetext': auto ? C(122, 'Automatic') : null });
  input.addEventListener('input', () => { out.textContent = input.value; });
  input.addEventListener('change', () => onSet(Number(input.value)));
  return h('label', { class: 'ts-slider' + (auto ? ' auto' : '') }, h('span', { text: label }), input, out);
}

function tsElementPanel(o, colors) {
  const els = tsScreen(o, TS.page).els;
  const e0 = els.find((x) => x.id === TS.sel);
  if (!e0) return null;
  const e = tsMerged(o, e0, TS.cls);
  const [W, H] = TS_CLASSES[TS.cls];
  const r = tsRect(e, W, H);
  const set = (fn) => tsEdit((x) => { const t = tsOwnEls(x, TS.page).find((y) => y.id === TS.sel); if (t) fn(t, x); });
  const geo = (k) => (v) => { const nr = { ...r, [k]: v }; tsCommitRect(TS.sel, nr); };
  const kindLabel = e.kind === 'list' ? tsListName(e) : (tsKindOf(e) || { label: () => e.kind }).label();
  const nodes = [
    h('div', { class: 'ts-elhead' }, h('h3', { text: kindLabel }),
      /* Always there: a part the page needs says why it stays (the
       * user: "perché non posso togliere i giocati di recente?"). */
      h('button', { type: 'button', class: 'ts-icon danger' + (tsCanDelete(o, e0) ? '' : ' off'), title: tsCanDelete(o, e0) ? C(618, 'Delete') + ' (Canc)' : T(tsWhyKept(o, e0)),
        data: { key: 'ts-del-top' }, on: { click: () => (tsCanDelete(o, e0) ? tsDelete() : toast(T(tsWhyKept(o, e0)))) } }, icon('trash-can'))),
    h('div', { class: 'ts-grid2' },
      tsField('X', Math.round(r.x), geo('x')), tsField('Y', Math.round(r.y), geo('y')),
      tsField(T('ts_w'), Math.round(r.w), geo('w')), tsField(T('ts_h'), Math.round(r.h), geo('h'))),
  ];
  nodes.push(tsAlignRow(1));
  if (TS.cls !== TS_BASE) {
    const ov = o.overrides && o.overrides[TS.cls] && o.overrides[TS.cls][TS.sel];
    if (!ov) {
      nodes.push(tlSeg(T('ts_scope'), [['all', T('tl_mode_shapes')], ['one', TS.cls]], TS.scope,
        (v) => { if (v) { TS.scope = v; tsRepaint(); } }, 'ts-scope-'));
    } else nodes.push(h('div', { class: 'notice ts-ov', text: T('ts_only_here', TS.cls) },
      ov ? button(T('ts_reset_here'), () => tsEdit((x) => { delete x.overrides[TS.cls][TS.sel]; }), { key: 'ts-ovreset' }) : null));
  }
  if (e.kind === 'rect') {
    nodes.push(tsSwatch(T(e0.shape === 'line' ? 'ts_line_color' : 'ts_fill'), e0.fill, colors, (v) => set((t) => { t.fill = v; })));
    if (!e0.shape || e0.shape === 'rect') nodes.push(tsSlider(T('ts_radius'), Number(e0.radius) || 0, 0, 60, (v) => set((t) => { t.radius = v; })));
  }
  if (e.kind === 'text' && !e0.bind) {
    nodes.push(tsField(T('ts_text'), e0.text || '', (v) => set((t) => { t.text = v; }), { type: 'text' }));
  }
  if (e.kind === 'hint') {
    nodes.push(tlSeg(T('tl_bind'), TS_HINT_BINDS.map((b) => [b, tlWord(b)]), e0.bind, (v) => set((t) => { t.bind = v; }), 'ts-hb-'));
  }
  if (e.kind === 'hint' || TS_BAR_KINDS.includes(e.kind)) {
    nodes.push(tlSeg(T('tl_align'), [['left', tlWord('left')], ['center', tlWord('center')], ['right', tlWord('right')]], e0.align || 'left',
      (v) => set((t) => { if (v === 'left') delete t.align; else t.align = v; }), 'ts-al-'));
  }
  if (e.kind === 'cover' || e.kind === 'backdrop') {
    nodes.push(tsSlider(T('ts_radius'), Number(e0.radius) || 0, 0, 60, (v) => set((t) => { if (v) t.radius = v; else delete t.radius; })));
  }
  if (e.kind === 'actions') {
    nodes.push(tlSeg(T('tl_dir'), [['horizontal', T('tl_across')], ['vertical', T('tl_down')]], e0.direction || 'horizontal',
      (v) => v && set((t) => { if (v === 'vertical') t.direction = v; else delete t.direction; }), 'ts-adir-'),
    tlSeg(T('tl_labels'), [[true, T('tl_on')], [false, T('tl_off')]], !!e0.labels,
      (v) => v !== undefined && set((t) => { if (v) t.labels = true; else delete t.labels; }), 'ts-alab-'),
    tsSlider(T('tl_gap'), e0.gap === undefined ? 10 : Number(e0.gap), 0, 60, (v) => set((t) => { t.gap = v; })),
    tsSlider(T('ts_size'), Number(e0.font_size) || 16, 11, 40, (v) => set((t) => { t.font_size = v; })),
    tlSeg(T('tl_align'), [['left', tlWord('left')], ['center', tlWord('center')], ['right', tlWord('right')]], e0.align || 'left',
      (v) => v && set((t) => { if (v === 'left') delete t.align; else t.align = v; }), 'ts-aal-'),
    h('p', { class: 'ts-hint', text: T('tl_p_actions_hint') }));
  }
  if (e.kind === 'chips') {
    const corner = e0.radius === undefined ? 'pill' : Number(e0.radius) === 0 ? 'square' : 'rounded';
    nodes.push(tsSlider(T('ts_size'), Number(e0.font_size) || 16, 11, 40, (v) => set((t) => { t.font_size = v; })),
      tsSwatch(tlWord('fill'), e0.fill, colors, (v) => set((t) => { if (v) t.fill = v; else delete t.fill; })),
      tsSwatch(tlWord('text'), e0.color, colors, (v) => set((t) => { if (v) t.color = v; else delete t.color; })),
      tsSwatch(T('tl_border'), e0.border, colors, (v) => set((t) => { if (!v) { delete t.border; delete t.border_w; return; } t.border = v; if (!t.border_w) t.border_w = 1; })),
      tsSlider(T('tl_border_w'), Number(e0.border_w) || 0, 0, 6, (v) => set((t) => { if (v) t.border_w = v; else { delete t.border_w; delete t.border; } })),
      tlSeg(T('ts_radius'), [['pill', tlWord('pill')], ['rounded', tlWord('rounded')], ['square', tlWord('square')]], corner,
        (v) => v && set((t) => { if (v === 'pill') delete t.radius; else t.radius = v === 'square' ? 0 : 6; }), 'ts-chr-'),
      tlSeg(tlWord('weight'), [[400, T('tl_regular')], [700, T('tl_bold')], [900, T('tl_black')]], e0.weight,
        (v) => set((t) => { if (v) t.weight = v; else delete t.weight; }), 'ts-chw-'),
      ...tsTextFont(e0, set, 'ts-chf-'));
  }
  if (e.kind === 'description' || e.kind === 'caption') {
    nodes.push(tsSwatch(T('ts_bg_color'), e0.color, colors, (v) => set((t) => { t.color = v; })),
      tsSlider(T('ts_size'), Number(e0.font_size) || 14, 11, 48, (v) => set((t) => { t.font_size = v; })),
      tlSeg(T('tl_align'), [['left', tlWord('left')], ['center', tlWord('center')], ['right', tlWord('right')]], e0.align || 'left',
        (v) => v && set((t) => { if (v === 'left') delete t.align; else t.align = v; }), 'ts-dal-'));
  }
  const libList = e.kind === 'list' && TS.page === 'game_list' && e0.bind === 'games';
  if (e.kind === 'list' && (TS.page === 'home' || libList)) nodes.push(...tsListPanel(o, e0, set, colors));
  if (e.kind === 'list' && TS.page !== 'home' && !libList) {
    if (e0.bind === 'games') {
      nodes.push(tlSeg(T('tl_columns'), [[0, tlWord('default')], [2, '2'], [3, '3'], [4, '4'], [5, '5'], [6, '6']], e0.columns || 0,
        (v) => set((t) => { if (v) t.columns = v; else delete t.columns; }), 'ts-col-'));
    }
    if (e0.bind === 'rows') {
      nodes.push(tlSeg(T('tl_titles'), [[true, T('tl_on')], [false, T('tl_off')]], e0.titles !== false,
        (v) => set((t) => { if (v) delete t.titles; else t.titles = false; }), 'ts-ti-'));
    }
    if (e0.bind === 'rows' || e0.bind === 'games') {
      nodes.push(tlSeg(T('tl_info'), [[true, T('tl_on')], [false, T('tl_off')]], e0.info !== false,
        (v) => set((t) => { if (v) delete t.info; else t.info = false; }), 'ts-in-'));
    }
    if (e0.bind === 'details') {
      nodes.push(button(T('tl_split_parts'), () => tsEdit((x) => { tsSplitDetails(tsOwnEls(x, TS.page)); TS.sel = null; }), { icon: 'layer-group', key: 'ts-split-details', cls: 'primary' }),
        h('p', { class: 'ts-hint', text: T('tl_split_parts_hint') }));
    }
    nodes.push(h('p', { class: 'ts-hint', text: T('tl_list_hint') }));
  }
  if (['text', 'clock'].includes(e.kind)) {
    nodes.push(tsSwatch(T('ts_bg_color'), e0.color, colors, (v) => set((t) => { t.color = v; })));
    nodes.push(tsSlider(T('ts_size'), Number(e0.font_size) || 16, 11, 72, (v) => set((t) => { t.font_size = v; })));
  }
  if (e.kind === 'image') nodes.push(button(T('ts_replace_image'), () => tsPickImage(TS.sel), { icon: 'image', key: 'ts-img' }));
  const lists = tsScreen(o, TS.page).els.filter((x) => x.kind === 'list').length;
  if (e.kind === 'list' && TS.page === 'home') {
    nodes.push(h('div', { class: 'ts-row' },
      button(T('ts_duplicate'), () => tsDuplicate(), { icon: 'copy', key: 'ts-dup' }),
      lists > 1 ? button(C(618, 'Delete'), () => tsDelete(), { icon: 'trash-can', key: 'ts-del', cls: 'danger' }) : null));
  }
  if (!tsCanDelete(o, e0)) nodes.push(h('p', { class: 'ts-hint', data: { key: 'ts-del-why' }, text: T(tsWhyKept(o, e0)) }));
  if (e.kind !== 'list') {
    nodes.push(tsAdv(tsSlider(T('ts_rotation'), Number(e0.rot) || 0, -180, 180, (v) => set((t) => { if (v) t.rot = v; else delete t.rot; }))));
    nodes.push(h('div', { class: 'ts-row' },
      button(T('ts_duplicate'), () => tsDuplicate(), { icon: 'copy', key: 'ts-dup' }),
      button(C(618, 'Delete'), () => tsDelete(), { icon: 'trash-can', key: 'ts-del', cls: 'danger' })));
  }
  return nodes;
}

/* A text's font (the theme's text or title font) and capitals. */
/* The fonts a theme can pick (theming.md "Fonts"): the image's catalogue
 * (nuubos-themes/src/fonts, /usr/share/nuubos/fonts) and its system fonts.
 * A pick is copied into the theme's fonts/, so a shared theme carries it. */
const TS_FONT_DIR = '/usr/share/nuubos/fonts/';
const TS_FONTS = [
  ['retro', [['PressStart2P-Regular.ttf', 'Press Start 2P'], ['VT323-Regular.ttf', 'VT323'], ['Silkscreen-Regular.ttf', 'Silkscreen'], ['ShareTechMono-Regular.ttf', 'Share Tech Mono']]],
  ['fun', [['Bangers-Regular.ttf', 'Bangers'], ['LuckiestGuy-Regular.ttf', 'Luckiest Guy'], ['TitanOne-Regular.ttf', 'Titan One'], ['Shrikhand-Regular.ttf', 'Shrikhand'], ['Creepster-Regular.ttf', 'Creepster']]],
  ['tech', [['Audiowide-Regular.ttf', 'Audiowide'], ['RussoOne-Regular.ttf', 'Russo One'], ['ChakraPetch-Bold.ttf', 'Chakra Petch'], ['Righteous-Regular.ttf', 'Righteous'], ['BlackOpsOne-Regular.ttf', 'Black Ops One'], ['Bungee-Regular.ttf', 'Bungee']]],
  ['elegant', [['AbrilFatface-Regular.ttf', 'Abril Fatface'], ['PlayfairDisplaySC-Bold.ttf', 'Playfair Display SC'], ['Lobster-Regular.ttf', 'Lobster'], ['Pacifico-Regular.ttf', 'Pacifico']]],
  ['hand', [['PatrickHand-Regular.ttf', 'Patrick Hand'], ['SpecialElite-Regular.ttf', 'Special Elite'], ['Kalam-Bold.ttf', 'Kalam']]],
  ['display', [['BebasNeue-Regular.ttf', 'Bebas Neue'], ['Monoton-Regular.ttf', 'Monoton'], ['RubikMonoOne-Regular.ttf', 'Rubik Mono One']]],
  ['plain', [['Lato-Regular.ttf', 'Lato'], ['Lato-Bold.ttf', 'Lato Bold'],
    ['/usr/share/fonts/cantarell/Cantarell-Regular.otf', 'Cantarell'], ['/usr/share/fonts/cantarell/Cantarell-Bold.otf', 'Cantarell Bold'],
    ['/usr/share/fonts/dejavu/DejaVuSans.ttf', 'DejaVu Sans'], ['/usr/share/fonts/dejavu/DejaVuSans-Bold.ttf', 'DejaVu Sans Bold'],
    ['/usr/share/fonts/dejavu/DejaVuSansCondensed-Bold.ttf', 'DejaVu Sans Condensed'], ['/usr/share/fonts/dejavu/DejaVuSerif.ttf', 'DejaVu Serif'],
    ['/usr/share/fonts/dejavu/DejaVuSerif-Bold.ttf', 'DejaVu Serif Bold'], ['/usr/share/fonts/dejavu/DejaVuSansMono.ttf', 'DejaVu Sans Mono'],
    ['/usr/share/fonts/dejavu/DejaVuSansMono-Bold.ttf', 'DejaVu Sans Mono Bold']]],
];
const tsFontSrc = (f) => (f.startsWith('/') ? f : TS_FONT_DIR + f);
const tsFontBase = (p) => String(p || '').split('/').pop();
const TS_FONT_SAMPLE = 'Small System. Big Adventures. 0123456789';

/* A catalogue font into the theme folder: fonts/<file>. */
async function tsCopyFont(src) {
  const base = tsFontBase(src);
  const name = 'fonts/' + base;
  const r = await fetch('/api/download?' + new URLSearchParams({ p: src }), { credentials: 'same-origin' });
  if (!r.ok) throw new ApiError('path', r.status);
  const blob = await r.blob();
  await upload(THEMES_EDIT + '/' + TS.id, new File([blob], base), { name, replace: true, mkdirs: true });
  return name;
}

/* A font of the user's own (TTF/OTF) into fonts/. */
function tsUploadFont(done) {
  const input = h('input', { type: 'file', accept: '.ttf,.otf' });
  input.addEventListener('change', async () => {
    const f = input.files[0];
    if (!f) return;
    const name = 'fonts/' + f.name.toLowerCase().replace(/[^a-z0-9.]+/g, '-');
    try { await upload(THEMES_EDIT + '/' + TS.id, f, { name, replace: true, mkdirs: true }); } catch (e) { toast(T('upload_failed', f.name), reason(e.code), true); return; }
    TS_FACES.delete(name);
    done(name);
  });
  input.click();
}

/* The font picker: the theme's UI / title fonts (theme: true), or
 * nuubOS's (none: true, for the theme's own font slots), the catalogue in
 * groups, the theme's own files, upload. onPick gets the stored value
 * ('ui', 'title', '' for none, or fonts/<file>); a sample line shows it. */
function tsFontPick(label, cur, onPick, key, opts = {}) {
  const own = new Set();
  const doc = tsDoc() || {};
  const scan = (v) => {
    if (typeof v === 'string' && /^fonts\/.+\.(ttf|otf)$/i.test(v)) own.add(v);
    else if (v && typeof v === 'object') for (const x of Object.values(v)) scan(x);
  };
  scan(doc);
  const cat = new Set(TS_FONTS.flatMap(([, l]) => l.map(([f]) => tsFontBase(f))));
  const sel = h('select', { class: 'ts-fontsel', data: { key: key + 'sel' } });
  const opt = (v, text) => { const o = h('option', { text }); o.value = v; if (v === cur) o.selected = true; return o; };
  const group = (text, items) => { const g = h('optgroup'); g.label = text; g.append(...items); return g; };
  if (opts.none) sel.append(opt('', T('ts_font_none')));
  if (opts.theme !== false) sel.append(group(T('ts_fg_theme'), [opt('ui', T('tl_font_ui')), opt('title', T('tl_font_title'))]));
  for (const [g, list] of TS_FONTS) sel.append(group(T('ts_fg_' + g), list.map(([f, n]) => opt('fonts/' + tsFontBase(f), n))));
  const mine = [...own].filter((v) => !cat.has(tsFontBase(v)));
  if (cur && /^fonts\//.test(cur) && !cat.has(tsFontBase(cur)) && !mine.includes(cur)) mine.push(cur);
  if (mine.length) sel.append(group(T('ts_fg_own'), mine.map((v) => opt(v, tsFontBase(v)))));
  sel.append(opt('__upload', T('ts_font_upload')));
  sel.addEventListener('change', async () => {
    const v = sel.value;
    if (v === '__upload') { tsUploadFont(onPick); sel.value = cur; return; }
    const hit = TS_FONTS.flatMap(([, l]) => l).find(([f]) => 'fonts/' + tsFontBase(f) === v);
    if (hit && !own.has(v)) {
      try { await tsCopyFont(tsFontSrc(hit[0])); } catch (e) { toast(T('upload_failed', hit[1]), reason(e.code), true); sel.value = cur; return; }
      TS_FACES.delete(v);
    }
    onPick(v);
  });
  const sample = h('div', { class: 'ts-fontsample', style: cur === '' ? '' : tsFam(cur), text: TS_FONT_SAMPLE });
  return h('div', { class: 'ts-style ts-fontpick' }, h('span', { text: label }), sel, sample);
}

function tsTextFont(e0, set, key) {
  return [tsFontPick(T('tl_font'), e0.font || 'ui', (v) => set((t) => { if (v && v !== 'ui') t.font = v; else delete t.font; }), key + 'f-'),
  tlSeg(T('tl_uppercase'), [[true, T('tl_on')], [false, T('tl_off')]], !!e0.uppercase,
    (v) => v !== undefined && set((t) => { if (v) t.uppercase = true; else delete t.uppercase; }), key + 'u-')];
}

/* A rect's look, on the page and in a card: its shape, a gradient,
 * outline, shadow and the shadow's colour. */
function tsRectStyle(e0, set, colors) {
  const nodes = [];
  const shapes = ['rect', 'line', 'ellipse', 'triangle', 'diamond', 'arrow', 'star', 'chevron', 'hexagon'];
  nodes.push(h('div', { class: 'ts-style' }, h('span', { text: T('ts_shape_kind') }),
    h('div', { class: 'ts-seg ts-shapes' }, ...shapes.map((sh) => h('button', {
      type: 'button', class: (e0.shape || 'rect') === sh ? 'on' : '', title: T(sh === 'rect' ? 'ts_rect' : 'ts_sh_' + sh), data: { key: 'tl-shape-' + sh },
      on: { click: () => set((t) => { if (sh === 'rect') delete t.shape; else t.shape = sh; if (sh === 'line' && !t.border_w) t.border_w = 3; }) } },
      tsShapeSvg(sh === 'rect' ? '' : sh, sh === 'line' ? 'none' : undefined, sh === 'line' ? 'currentColor' : '', sh === 'line' ? 3 : 0))))));
  {
    nodes.push(tlSeg(T('ts_gradient'), [['none', T('tl_none')], ['down', T('ts_grad_down')], ['across', T('ts_grad_across')], ['diagonal', T('ts_grad_diag')]], e0.gradient || 'none',
      (v) => v && set((t) => { if (v === 'none') { delete t.gradient; delete t.fill2; } else { t.gradient = v; if (!t.fill2) t.fill2 = 'accent-muted'; } }), 'tl-grad-'));
    if (e0.gradient) nodes.push(tsSwatch(T('ts_fill2'), e0.fill2, colors, (v) => set((t) => { t.fill2 = v; }), false));
  }
  nodes.push(tsSwatch(T('tl_border'), e0.border, colors, (v) => set((t) => { if (!v) { delete t.border; delete t.border_w; return; } t.border = v; if (!t.border_w) t.border_w = 2; })),
    tsSlider(T(e0.shape === 'line' ? 'tl_thickness' : 'tl_border_w'), Number(e0.border_w) || 0, 0, 16, (v) => set((t) => { if (v) t.border_w = v; else { delete t.border_w; delete t.border; } })),
    tsSlider(T('tl_shadow'), Number(e0.shadow) || 0, 0, 32, (v) => set((t) => { if (v) t.shadow = v; else { delete t.shadow; delete t.shadow_color; } })));
  if (e0.shadow) nodes.push(tsSwatch(T('ts_shadow_color'), e0.shadow_color, colors, (v) => set((t) => { if (v) t.shadow_color = v; else delete t.shadow_color; })));
  return nodes;
}

/* A text's box (round 4): where the words sit, several lines, letter
 * spacing, a shadow behind them for text over pictures. */
function tsTextBox(e0, set, colors, key, opts) {
  const o = opts || {};
  const nodes = [];
  if (o.valign !== false) {
    nodes.push(tlSeg(T('ts_valign'), [['top', T('tl_top')], ['center', tlWord('center')], ['bottom', T('tl_bottom')]], e0.valign || 'center',
      (v) => v && set((t) => { if (v === 'center') delete t.valign; else t.valign = v; }), key + 'va-'));
  }
  if (o.wrap !== false) {
    nodes.push(tlSeg(T('ts_wrap'), [[true, T('tl_on')], [false, T('tl_off')]], !!e0.wrap,
      (v) => v !== undefined && set((t) => { if (v) t.wrap = true; else delete t.wrap; }), key + 'wr-'));
  }
  nodes.push(tsSlider(T('tl_letter_spacing'), Number(e0.letter_spacing) || 0, 0, 8, (v) => set((t) => { if (v) t.letter_spacing = v; else delete t.letter_spacing; })),
    tsSwatch(T('ts_text_shadow'), e0.text_shadow, colors, (v) => set((t) => { if (v) t.text_shadow = v; else delete t.text_shadow; })));
  nodes.forEach(tsAdv);
  return nodes;
}

/* How a picture fills its box. */
function tsFitSeg(e0, set, key, def) {
  return tlSeg(T('ts_fit'), [['contain', T('ts_fit_contain')], ['cover', T('ts_fit_cover')], ['stretch', T('ts_fit_stretch')]], e0.fit || def,
    (v) => v && set((t) => { if (v === def) delete t.fit; else t.fit = v; }), key + 'fit-');
}

/* A page's own controls: customize it, and whose bars it shows. */
function tsScreenPanel(o, page) {
  const scr = (o.screens && o.screens[page]) || {};
  const free = Array.isArray(scr.elements);
  const nodes = [h('h3', { text: T('tl_screen') })];
  /* Also on a clean screen (New From Scratch): it adds nuubOS's pieces. */
  const pieces = free && scr.elements.some((e) => e.kind === 'hint' || TS_BAR_KINDS.includes(e.kind));
  if (scr.bars !== 'theme' || !pieces) {
    nodes.push(button(T('tl_customize'), () => tsCustomize(page), { icon: 'layer-group', key: 'ts-custom-' + page, cls: 'primary' }),
      h('p', { class: 'ts-hint', text: T('tl_customize_hint') }));
  }
  if (free) {
    nodes.push(tlSeg(T('tl_bars'), [['native', T('tl_bars_native')], ['theme', T('tl_bars_theme')]], scr.bars === 'theme' ? 'theme' : 'native',
      (v) => tsEdit((x) => { if (v === 'theme') x.screens[page].bars = 'theme'; else delete x.screens[page].bars; }), 'ts-bars-'),
    h('p', { class: 'ts-hint', text: T('tl_bars_hint') }));
  }
  return nodes;
}

function tsDuplicate() {
  const ids = tsSelIds();
  const els = tsScreen(tsVDoc(), TS.page).els.filter((e) => ids.includes(e.id) && (e.kind !== 'list' || TS.page === 'home'));
  if (els.length) tsAddCopies(els, 12);
}

/* ------------------------------------------- Home engine: a list */

/* nuubOS's rows as lists of their own: Recently Played, Systems, Apps
 * in the rows' rectangle (u), each then moved, sized and drawn freely. */
function tsSplitRows(els) {
  const i = els.findIndex((e) => e.kind === 'list' && (e.bind || 'rows') === 'rows');
  if (i < 0) return;
  const r = els[i];
  const x = Array.isArray(r.pos) ? r.pos[0] : 0;
  const y = Array.isArray(r.pos) && typeof r.pos[1] === 'number' ? r.pos[1] : 50;
  const w = Array.isArray(r.size) ? r.size[0] : '100%';
  const hh = Array.isArray(r.size) && typeof r.size[1] === 'number' ? r.size[1] : 380;
  const a = Math.round(hh * 0.52), b = Math.round(hh * 0.24), c = hh - a - b - 16;
  els.splice(i, 1,
    { id: tsNewId(els, 'recent'), kind: 'list', bind: 'recent', layout: 'carousel', pos: [x, y], size: [w, a] },
    { id: tsNewId(els, 'systems'), kind: 'list', bind: 'systems', layout: 'carousel', pos: [x, y + a + 8], size: [w, b] },
    { id: tsNewId(els, 'apps'), kind: 'list', bind: 'apps', layout: 'carousel', pos: [x, y + a + b + 16], size: [w, c] });
}

/* A new list on Home: nuubOS's rows become lists first (a Home of the
 * engine shows lists only). */
function tsAddList() {
  tsEdit((o) => {
    const els = tsOwnEls(o, TS.page);
    if (TS.page === 'home') tsSplitRows(els);
    const id = tsNewId(els, 'list');
    els.push({ id, kind: 'list', bind: TS.page === 'home' ? 'recent' : TS_PAGES.find((p) => p.id === TS.page).bind,
      layout: 'carousel', pos: [40, 120], size: [300, 180] });
    TS.sel = id;
  });
}

/* Game Details' list into its parts, inside the list's rectangle as
 * nuubOS lays them out: the cover on the left; system, title, info,
 * badges and the description beside it; the actions and their caption
 * at the bottom (u at 640x480). */
function tsSplitDetails(els) {
  const i = els.findIndex((e) => e.kind === 'list' && e.bind === 'details');
  if (i < 0) return;
  const [W, H] = TS_CLASSES[TS_BASE];
  const r = tsRect(els[i], W, H);
  els.splice(i, 1);
  const pad = 16, barH = 48, capH = 22;
  const barY = r.y + r.h - capH - 8 - barH;
  const heroH = barY - 12 - (r.y + pad);
  const cw = Math.round(Math.min(heroH * 0.72, r.w * 0.36)), chh = Math.round(cw / 0.72);
  const tx = r.x + pad + cw + 20, tw = r.x + r.w - pad - tx;
  const y0 = r.y + pad;
  const R = (v) => Math.round(v);
  /* Across in % of the width, so a square or wide screen keeps every
   * part on it; down in u. */
  const P = (v) => Math.round(v / W * 1000) / 10 + '%';
  const add = (e) => {
    e.id = tsNewId(els, e.id);
    e.pos = [P(e.pos[0]), e.pos[1]];
    e.size = [P(e.size[0]), e.size[1]];
    els.push(e);
  };
  add({ id: 'cover', kind: 'cover', pos: [R(r.x + pad), R(y0)], size: [cw, Math.min(chh, R(heroH))], radius: 12 });
  add({ id: 'system', kind: 'text', bind: 'game.system', pos: [R(tx), R(y0)], size: [R(tw), 18], font_size: 12, weight: 700, color: 'accent' });
  add({ id: 'title', kind: 'text', bind: 'game.name', pos: [R(tx), R(y0 + 20)], size: [R(tw), 36], font_size: 24, weight: 700, color: 'text' });
  add({ id: 'info', kind: 'text', bind: 'game.meta', pos: [R(tx), R(y0 + 58)], size: [R(tw), 20], font_size: 13, color: 'text-secondary' });
  add({ id: 'chips', kind: 'chips', pos: [R(tx), R(y0 + 82)], size: [R(tw), 30], font_size: 16 });
  add({ id: 'description', kind: 'description', pos: [R(tx), R(y0 + 118)], size: [R(tw), Math.max(30, R(barY - 12 - (y0 + 118)))], font_size: 14, color: 'text-secondary' });
  add({ id: 'actions', kind: 'actions', pos: [R(r.x + pad), R(barY)], size: [R(r.w - 2 * pad), barH], font_size: 16 });
  add({ id: 'caption', kind: 'caption', pos: [R(r.x + pad), R(barY + barH + 6)], size: [R(r.w - 2 * pad), capH], font_size: 13, color: 'text-secondary' });
}

/* A system's games drawn by the engine: any layout but the grid, or the
 * theme's own card (theming.md "Game list engine"). */
function tsLibEngine(e) {
  return TS.page === 'game_list' && e.bind === 'games' && ((e.layout && e.layout !== 'grid')
    || (Array.isArray(e.template) && e.template.length > 0) || Array.isArray(e.item));
}

/* A list's name in the layers and on the stage: what it shows. */
function tsListName(e) {
  if (tsLibEngine(e)) return T('tl_src_games') + ' · ' + T((TS_LAYOUTS.find(([v]) => v === e.layout) || [0, 'te_grid'])[1]);
  if (TS.page !== 'home' || !e.bind || e.bind === 'rows') return T('ts_content');
  const src = (TS_SOURCES.find(([v]) => v === e.bind) || [0, 'ts_content'])[1];
  return T(src) + (e.layout && e.layout !== 'carousel' ? ' · ' + T((TS_LAYOUTS.find(([v]) => v === e.layout) || [0, 'te_carousel'])[1]) : '');
}

const TS_SOURCES = [['rows', 'tl_src_rows'], ['recent', 'tl_r_recent'], ['systems', 'tl_r_systems'],
  ['collections', 'tl_r_collections'], ['apps', 'tl_r_apps'], ['games', 'tl_src_games']];
const TS_LAYOUTS = [['carousel', 'te_carousel'], ['grid', 'te_grid'], ['list', 'tl_list'], ['wheel', 'tl_l_wheel'],
  ['hero', 'tl_l_hero'], ['shelf', 'tl_l_shelf']];
const TS_ITEM_BINDS = [['item.title', 'tl_it_title'], ['item.system', 'tl_it_system'], ['item.detail', 'tl_it_detail'],
  ['item.last_played', 'ts_game_last'], ['item.playtime', 'ts_game_time'], ['item.tag', 'tl_it_tag'], ['', 'ts_text']];

/* Source, layout, card size, spacing, focus and the card's own design
 * (theming.md "Home engine"). */
function tsListPanel(o, e0, set, colors) {
  const segOf = (label, opts, cur, fn, key) => tlSeg(label, opts.map(([v, k]) => [v, T(k)]), cur, fn, key);
  /* A system's game list: always its games, nuubOS's grid by default. */
  const lib = TS.page === 'game_list';
  const nodes = lib ? [] : [segOf(T('tl_bind'), TS_SOURCES, e0.bind || 'rows', (v) => v && set((t) => {
    t.bind = v;
    if (v === 'rows') { delete t.scope; t.layout = 'carousel'; return; }
    delete t.titles; delete t.info;
    if (v === 'games' && !t.scope) {
      const other = tsScreen(tsDoc(), TS.page).els.find((x) => x.kind === 'list' && x.id !== t.id && ['systems', 'collections'].includes(x.bind));
      t.scope = other ? 'follow:' + other.id : 'collection:favorites';
    }
    if (v !== 'games') delete t.scope;
  }), 'ts-src-')];
  if (!lib && (e0.bind === 'rows' || !e0.bind)) {
    nodes.push(tlSeg(T('tl_titles'), [[true, T('tl_on')], [false, T('tl_off')]], e0.titles !== false,
      (v) => set((t) => { if (v) delete t.titles; else t.titles = false; }), 'ts-ti-'),
    tlSeg(T('tl_info'), [[true, T('tl_on')], [false, T('tl_off')]], e0.info !== false,
      (v) => set((t) => { if (v) delete t.info; else t.info = false; }), 'ts-in-'),
    button(T('tl_split'), () => tsEdit((x) => { tsSplitRows(tsOwnEls(x, TS.page)); TS.sel = null; }), { icon: 'layer-group', key: 'ts-split', cls: 'primary' }),
    h('p', { class: 'ts-hint', text: T('tl_rows_hint') }));
    return nodes;
  }
  if (!lib && e0.bind === 'games') {
    const others = tsScreen(o, TS.page).els.filter((x) => x.kind === 'list' && x.id !== e0.id && ['systems', 'collections'].includes(x.bind));
    if (others.length) {
      nodes.push(tlSeg(T('tl_of'), others.map((x) => ['follow:' + x.id, x.id]), e0.scope, (v) => v && set((t) => { t.scope = v; }), 'ts-of-'));
    }
    nodes.push(tsField(T('tl_scope'), e0.scope || '', (v) => set((t) => { if (v) t.scope = v; }), { type: 'text' }),
      h('p', { class: 'ts-hint', text: T('tl_scope_hint') }));
  }
  const lay = e0.layout || (lib ? 'grid' : 'carousel');
  nodes.push(segOf(T('tl_layout'), TS_LAYOUTS, lay, (v) => v && set((t) => { t.layout = v; }), 'ts-lay-'));
  const item = Array.isArray(e0.item) ? e0.item : null;
  const setItem = (i, v) => set((t) => {
    const it = Array.isArray(t.item) ? [...t.item] : [120, 160];
    it[i] = v;
    t.item = it;
  });
  nodes.push(h('h3', { text: T('tl_card') }),
    tsSlider(T('tl_card_w'), item ? item[0] : undefined, 20, 640, (v) => setItem(0, v), 120),
    tsSlider(T('tl_card_h'), item ? item[1] : undefined, 20, 480, (v) => setItem(1, v), 160),
    item ? button(T('tl_auto'), () => set((t) => { delete t.item; }), { key: 'ts-item-auto' }) : h('p', { class: 'ts-hint', text: T('tl_auto_hint') }),
    tsSlider(T('tl_gap'), e0.gap === undefined ? 12 : Number(e0.gap), 0, 60, (v) => set((t) => { t.gap = v; })),
    tsAdv(tsSlider(T('tl_zoom'), Math.round((e0.focus_scale || (['carousel', 'shelf'].includes(lay) ? 1.06 : 1)) * 100), 50, 160, (v) => set((t) => { t.focus_scale = v / 100; }))),
    tsAdv(tlSeg(T('tl_ring'), [[true, T('tl_on')], [false, T('tl_off')]], e0.ring !== false, (v) => v !== undefined && set((t) => { if (v) delete t.ring; else t.ring = false; }), 'ts-ring-')));
  /* nuubOS's cards with or without their cover art (no own design). */
  if (!(Array.isArray(e0.template) && e0.template.length)) {
    nodes.push(tlSeg(T('ts_covers'), [[true, T('tl_on')], [false, T('tl_off')]], e0.covers !== false,
      (v) => v !== undefined && set((t) => { if (v) delete t.covers; else t.covers = false; }), 'ts-covers-'));
  }
  if (lay === 'carousel') {
    nodes.push(tsAdv(tlSeg(T('tl_dir'), [['horizontal', T('tl_across')], ['vertical', T('tl_down')]], e0.direction || 'horizontal',
      (v) => v && set((t) => { if (v === 'vertical') t.direction = v; else delete t.direction; }), 'ts-dir-')));
  }
  if (lay === 'grid') {
    nodes.push(tlSeg(T('tl_columns'), [[0, tlWord('default')], [2, '2'], [3, '3'], [4, '4'], [5, '5'], [6, '6']], e0.columns || 0,
      (v) => set((t) => { if (v) t.columns = v; else delete t.columns; }), 'ts-col-'));
  }
  nodes.push(tsAdv(tlSeg(T('tl_wrap'), [[true, T('tl_on')], [false, T('tl_off')]], e0.wrap === undefined ? lay === 'wheel' : e0.wrap,
    (v) => v !== undefined && set((t) => { t.wrap = v; }), 'ts-wrap-')),
  tsAdv(tlSeg(T('tl_keep_center'), [[true, T('tl_on')], [false, T('tl_off')]], e0.center === undefined ? ['wheel', 'hero'].includes(lay) : e0.center,
    (v) => v !== undefined && set((t) => { t.center = v; }), 'ts-center-')));
  nodes.push(...tsCardEditor(e0, set, colors));
  if (lib && !tsLibEngine(e0)) {
    nodes.push(tlSeg(T('tl_info'), [[true, T('tl_on')], [false, T('tl_off')]], e0.info !== false,
      (v) => set((t) => { if (v) delete t.info; else t.info = false; }), 'ts-in-'));
  }
  nodes.push(h('p', { class: 'ts-hint', text: T(lib ? 'tl_lib_hint' : 'tl_list_hint2') }));
  return nodes;
}

/* The card's own design: a small canvas of one card where its pieces are
 * dragged and sized (stored in % of the card, so any card size keeps
 * them), and the selected piece's settings. */
const TS_CARD = { sel: null, full: null, nudge: null };
/* Ready-made card designs (the user: "non capisco cosa posso fare con il
 * design della scheda"): a click gives the list that design, then every
 * piece can be moved and styled. Pieces in % of the card; `item` = the
 * card size a design needs (a row is wide). */
const TS_CARD_DESIGNS = [
  ['cover', 'tl_cd_cover', null, [{ k: 'cover', kind: 'cover', pos: [0, 0], size: ['100%', '100%'], radius: 10 }]],
  ['band', 'tl_cd_band', null, [
    { k: 'cover', kind: 'cover', pos: [0, 0], size: ['100%', '100%'], radius: 10 },
    { k: 'band', kind: 'rect', fill: '#000000aa', pos: [0, '78%'], size: ['100%', '22%'] },
    { k: 'title', kind: 'text', bind: 'item.title', color: 'text', font_size: 13, pos: ['5%', '78%'], size: ['90%', '22%'] }]],
  ['below', 'tl_cd_below', null, [
    { k: 'cover', kind: 'cover', pos: [0, 0], size: ['100%', '78%'], radius: 8 },
    { k: 'title', kind: 'text', bind: 'item.title', color: 'text', font_size: 13, align: 'center', pos: [0, '80%'], size: ['100%', '20%'] }]],
  ['row', 'tl_cd_row', [300, 72], [
    { k: 'cover', kind: 'cover', pos: ['2%', '8%'], size: ['22%', '84%'], radius: 6 },
    { k: 'title', kind: 'text', bind: 'item.title', color: 'text', font_size: 16, weight: 700, pos: ['28%', '8%'], size: ['70%', '46%'] },
    { k: 'detail', kind: 'text', bind: 'item.system', color: 'text-secondary', font_size: 12, pos: ['28%', '54%'], size: ['70%', '38%'] }]],
  ['poster', 'tl_cd_poster', null, [
    { k: 'cover', kind: 'cover', pos: [0, 0], size: ['100%', '100%'], radius: 4 },
    { k: 'band', kind: 'rect', fill: 'accent', pos: [0, '80%'], size: ['100%', '20%'], visible_when: 'focused' },
    { k: 'title', kind: 'text', bind: 'item.title', color: 'accent-text', font_size: 13, weight: 700, align: 'center', pos: ['4%', '80%'], size: ['92%', '20%'], visible_when: 'focused' }]],
  ['tile', 'tl_cd_tile', null, [
    { k: 'bg', kind: 'rect', fill: 'surface', pos: [0, 0], size: ['100%', '100%'], radius: 12 },
    { k: 'title', kind: 'text', bind: 'item.title', color: 'text', font_size: 16, weight: 700, align: 'center', wrap: true, pos: ['8%', '22%'], size: ['84%', '44%'] },
    { k: 'detail', kind: 'text', bind: 'item.system', color: 'text-secondary', font_size: 12, align: 'center', pos: ['8%', '70%'], size: ['84%', '18%'] }]],
];
const tsDesignOf = (id, d) => d[3].map(({ k, ...x }) => ({ id: id + '-' + k, ...x }));
/* Which ready design the template is (unchanged), else ''. */
function tsDesignNow(e0) {
  if (!Array.isArray(e0.template) || !e0.template.length) return 'native';
  const cur = JSON.stringify(e0.template);
  const d = TS_CARD_DESIGNS.find((x) => JSON.stringify(tsDesignOf(e0.id, x)) === cur);
  return d ? d[0] : '';
}
/* A card's pieces drawn small (the design tiles and the "others" view):
 * the cover as a sample picture, texts as lines, rects in their colour. */
function tsMiniCard(pieces, colors, w, hh, focused, item) {
  const box = h('div', { class: 'ts-dmini', style: `width:${w}px;height:${hh}px` });
  const [iw, ih] = Array.isArray(item) ? item : [120, 160];
  const len = (v, full) => (typeof v === 'string' && /%$/.test(v) ? parseFloat(v) / 100 * full : Number(v || 0) * full / (full === w ? iw : ih));
  for (const te of pieces) {
    if (te.hidden) continue;
    if (te.visible_when === 'focused' && !focused) continue;
    if (te.visible_when === 'unfocused' && focused) continue;
    const r = { x: len(te.pos && te.pos[0], w), y: len(te.pos && te.pos[1], hh), w: len(te.size && te.size[0], w), h: len(te.size && te.size[1], hh) };
    const st = `left:${r.x}px;top:${r.y}px;width:${r.w}px;height:${r.h}px;border-radius:${Math.min(r.w, r.h) * (Number(te.radius) || 0) / 60}px;`;
    if (te.kind === 'cover' || te.kind === 'image') box.append(h('i', { style: st + `background:radial-gradient(circle ${Math.min(r.w, r.h) * 0.2}px at 50% 40%, ${colors.text}cc 98%, transparent 100%), linear-gradient(160deg, ${colors.accent}, ${colors.surface} 70%)` }));
    else if (te.kind === 'rect') box.append(h('i', { style: st + `background:${tsColor(te.fill, colors) || colors.accent}` }));
    else if (te.kind === 'text') {
      const lh = Math.max(2, Math.min(r.h * 0.4, (Number(te.font_size) || 14) / 5));
      const x = te.align === 'center' ? r.x + r.w * 0.2 : te.align === 'right' ? r.x + r.w * 0.4 : r.x;
      box.append(h('i', { style: `left:${x}px;top:${r.y + (r.h - lh) / 2}px;width:${r.w * 0.6}px;height:${lh}px;border-radius:${lh}px;background:${tsColor(te.color, colors) || colors.text}` }));
    }
  }
  if (focused) box.classList.add('lit');
  return box;
}

function tsCardEditor(e0, set, colors) {
  const own = Array.isArray(e0.template) && e0.template.length > 0;
  const now = tsDesignNow(e0);
  const pick = (d) => set((t) => {
    if (!d) { delete t.template; return; }
    if (d[2]) t.item = d[2].slice(); else if (!Array.isArray(t.item)) t.item = [120, 160];
    t.template = tsDesignOf(t.id, d);
    TS_CARD.sel = null;
  });
  const tile = (key, label, mini, on, fn) => h('button', { type: 'button', class: 'ts-design' + (on ? ' on' : ''), data: { key: 'ts-design-' + key }, on: { click: fn } },
    mini, h('span', { text: label }));
  /* Fresh nodes each time: the side panel and the full editor both show them. */
  const tiles = () => {
    const nat = h('div', { class: 'ts-dmini native', style: 'width:44px;height:58px' }, icon('star'));
    const l = [tile('native', T('tl_card_native'), nat, now === 'native', () => pick(null)),
      ...TS_CARD_DESIGNS.map((d) => tile(d[0], T(d[1]), tsMiniCard(tsDesignOf('x', d), colors, d[2] ? 66 : 44, d[2] ? 26 : 58, true), now === d[0], () => pick(d)))];
    if (own && !now) l.push(tile('own', T('tl_card_own'), tsMiniCard(e0.template, colors, 44, 58, true, e0.item), true, () => {}));
    return l;
  };
  const nodes = [h('h3', { text: T('tl_design') }), h('p', { class: 'ts-hint', text: T('tl_card_intro') }),
    h('div', { class: 'ts-designs' }, ...tiles()),
    button(T('tl_cd_open'), () => tsCardOpen(e0.id), { icon: 'pen', key: 'ts-cd-open', cls: 'primary ts-cd-open' })];
  if (own) {
    const it = Array.isArray(e0.item) ? e0.item : [120, 160];
    const wide = it[0] > it[1] * 1.5;
    const mk = wide ? Math.min(110 / it[0], 50 / it[1]) : Math.min(60 / it[0], 80 / it[1]);
    nodes.push(h('div', { class: 'ts-cardwrap' },
      h('figure', {}, tsMiniCard(e0.template, colors, it[0] * mk, it[1] * mk, true, it), h('figcaption', { text: T('tl_cd_focused') })),
      h('figure', {}, tsMiniCard(e0.template, colors, it[0] * mk, it[1] * mk, false, it), h('figcaption', { text: T('tl_cd_others') }))));
  }
  if (TS_CARD.full === e0.id) tsCardFull(e0, set, colors, tiles, own);
  return nodes;
}

/* The card editor, full screen (the user 2026-12-24: "è quasi inusabile
 * perchè è troppo piccola in un lato... bisogna avere un editor tutto
 * schermo"): designs, new pieces and the list of pieces on the left, the
 * card large in the middle with the cards as the console shows them
 * below, the chosen piece's settings on the right. It is drawn again with
 * the side panel after every change; Esc or Done closes it. */
function tsCardPieceName(te) {
  return te.kind === 'text' ? (te.bind ? T((TS_ITEM_BINDS.find(([b]) => b === te.bind) || ['', 'ts_text'])[1]) : te.text || T('ts_text'))
    : te.kind === 'cover' ? T('tl_cover') : te.kind === 'image' ? T('ts_image') : T('ts_rect');
}
function tsCardOpen(id) {
  TS_CARD.full = id;
  TS_CARD.sel = null;
  tsPaint();
}
function tsCardClose() {
  TS_CARD.full = null;
  TS_CARD.sel = null;
  const ov = document.getElementById('ts-cardfull');
  if (ov) ov.remove();
  document.body.classList.remove('ts-cf-open');
}
function tsCardFull(e0, set, colors, tiles, own) {
  TS_CARD.seen = true;
  const it = Array.isArray(e0.item) ? e0.item : [120, 160];
  const left = [h('h3', { text: T('tl_design') }), h('div', { class: 'ts-designs' }, ...tiles())];
  const right = [];
  const center = [];
  const cw = Math.max(260, window.innerWidth - 300 - 360 - 64), ch = Math.max(220, window.innerHeight - 64 - 210);
  const k = Math.min(cw * 0.9 / it[0], ch * 0.92 / it[1], 6);
  const W = it[0] * k, H = it[1] * k;
  const pct = (v, full) => (typeof v === 'string' && /%$/.test(v) ? parseFloat(v) / 100 * full : Number(v || 0) * k);
  const box = h('div', { class: 'ts-card', style: `width:${W}px;height:${H}px` });
  const setEl = (id, fn) => set((t) => { const x = (t.template || []).find((y) => y.id === id); if (x) fn(x, t); });
  for (const te of (e0.template || [])) {
    const r = { x: pct(te.pos && te.pos[0], W), y: pct(te.pos && te.pos[1], H), w: pct(te.size && te.size[0], W), h: pct(te.size && te.size[1], H) };
    const n = h('div', { class: 'ts-cel' + (TS_CARD.sel === te.id ? ' sel' : ''), style: `left:${r.x}px;top:${r.y}px;width:${r.w}px;height:${r.h}px` });
    if (te.kind === 'rect') tsPaintRect(n, te, colors, k);
    if (te.hidden) n.classList.add('ts-hidden');
    if (te.kind === 'cover') { n.classList.add('cover'); n.append(icon('image')); n.style.borderRadius = (Number(te.radius) || 0) * k + 'px'; }
    if (te.kind === 'image') n.append(te.image ? h('img', { src: img(THEMES_EDIT + '/' + TS.id + '/' + te.image, 300), alt: '', draggable: 'false' }) : icon('image'));
    if (te.kind === 'text') n.append(h('span', { style: `color:${tsColor(te.color, colors) || colors.text};font-size:${(Number(te.font_size) || 16) * k}px;text-align:${te.align || 'left'};${te.uppercase ? 'text-transform:uppercase;' : ''}${tsFam(te.font)}${tsWordsCss(te, colors, (Number(te.font_size) || 16) * k, k)}`, text: te.bind ? T((TS_ITEM_BINDS.find(([b]) => b === te.bind) || ['', 'ts_text'])[1]) : te.text || '' }));
    if (te.visible_when) n.classList.add('when');
    /* drag to move, the corner to size; % of the card */
    const grip = h('i', { class: 'ts-cgrip' });
    n.append(grip);
    n.addEventListener('pointerdown', (ev) => {
      ev.preventDefault();
      ev.stopPropagation();
      TS_CARD.sel = te.id;
      const sizing = ev.target === grip;
      const x0 = ev.clientX, y0 = ev.clientY, r0 = { ...r };
      n.setPointerCapture(ev.pointerId);
      const mv = (e2) => {
        const dx = e2.clientX - x0, dy = e2.clientY - y0;
        if (sizing) { r.w = Math.max(4, r0.w + dx); r.h = Math.max(4, r0.h + dy); } else { r.x = r0.x + dx; r.y = r0.y + dy; }
        Object.assign(n.style, { left: r.x + 'px', top: r.y + 'px', width: r.w + 'px', height: r.h + 'px' });
      };
      const up = () => {
        n.removeEventListener('pointermove', mv);
        n.removeEventListener('pointerup', up);
        const p = (v, full) => Math.round(v / full * 1000) / 10 + '%';
        setEl(te.id, (x) => { x.pos = [p(r.x, W), p(r.y, H)]; x.size = [p(r.w, W), p(r.h, H)]; });
      };
      n.addEventListener('pointermove', mv);
      n.addEventListener('pointerup', up);
    });
    box.append(n);
  }
  if (own) {
    box.addEventListener('pointerdown', (ev) => { if (ev.target === box && TS_CARD.sel) { TS_CARD.sel = null; tsPaint(); } });
    center.push(h('div', { class: 'ts-cf-stage' }, h('figure', {}, box, h('figcaption', { text: T('tl_cd_focused') }))));
    /* The cards as the console lays them out: the focused one, then the others. */
    const g = 12, k2 = Math.max(0.2, Math.min(1.4, (cw - 40 - 3 * g) / (4 * it[0]), 150 / it[1]));
    center.push(h('div', { class: 'ts-cf-row' }, h('h3', { text: T('tl_cd_live') }),
      h('div', { class: 'ts-cf-cards', style: `gap:${g}px` },
        ...[true, false, false, false].map((f) => tsMiniCard(e0.template, colors, it[0] * k2, it[1] * k2, f, it)))));
  } else {
    center.push(h('div', { class: 'ts-cf-stage empty' }, h('p', { class: 'ts-hint', text: T('tl_cd_pick') })));
  }
  const add = (kind, extra) => set((t) => {
    t.template = t.template || [];
    let i = 1;
    while (t.template.some((y) => y.id === `${t.id}-${kind}-${i}`)) i++;
    const id = `${t.id}-${kind}-${i}`;
    t.template.push({ id, kind, pos: ['10%', '10%'], size: ['80%', kind === 'text' ? '15%' : '40%'], ...extra });
    TS_CARD.sel = id;
  });
  if (own) {
    left.push(h('div', { class: 'ts-add' },
      ...[['cover', 'film', T('tl_cover'), { radius: 8 }], ['text', 'pen', T('tl_it_title'), { bind: 'item.title', color: 'text', font_size: 14 }],
        ['rect', 'layer-group', T('ts_rect'), { fill: 'accent', radius: 6 }], ['image', 'image', T('ts_image'), {}]]
        .map(([kind, ic, label, extra]) => h('button', { type: 'button', class: 'ts-addbtn', data: { key: 'ts-cadd-' + kind },
          on: { click: () => add(kind, extra) } }, icon(ic), h('span', { text: label })))));
    /* The pieces, the front one on top: choose, show or hide, order. */
    const tl = e0.template;
    const name = tsCardPieceName;
    const kic = { cover: 'film', text: 'pen', rect: 'layer-group', image: 'image' };
    const move = (id, d) => set((t) => { const a = t.template; const i = a.findIndex((y) => y.id === id); const j = i + d; if (i < 0 || j < 0 || j >= a.length) return; [a[i], a[j]] = [a[j], a[i]]; });
    left.push(h('h3', { text: T('tl_cd_pieces') }), h('div', { class: 'ts-layers' }, ...tl.map((te, i) => h('div', {
      class: 'ts-layer' + (te.id === TS_CARD.sel ? ' on' : ''), data: { key: 'ts-cl-' + te.id },
      on: { click: () => { TS_CARD.sel = te.id; tsPaint(); } },
    }, icon(kic[te.kind] || 'layer-group'), h('span', { text: name(te) }),
    h('button', { type: 'button', class: 'ts-mini ts-eye' + (te.hidden ? ' off' : ''), title: T('ts_visible'),
      on: { click: (ev) => { ev.stopPropagation(); setEl(te.id, (x) => { if (x.hidden) delete x.hidden; else x.hidden = true; }); } } }, te.hidden ? '○' : '◉'),
    h('button', { type: 'button', class: 'ts-mini', title: T('ts_forward'), disabled: i === tl.length - 1, on: { click: (ev) => { ev.stopPropagation(); move(te.id, 1); } } }, '▲'),
    h('button', { type: 'button', class: 'ts-mini', title: T('ts_backward'), disabled: i === 0, on: { click: (ev) => { ev.stopPropagation(); move(te.id, -1); } } }, '▼'))).reverse()));
  }
  const te = (e0.template || []).find((x) => x.id === TS_CARD.sel);
  if (te) {
    const se = (fn) => setEl(te.id, fn);
    if (te.kind === 'text') {
      right.push(tlSeg(T('tl_bind'), TS_ITEM_BINDS.map(([b, key]) => [b, T(key)]), te.bind || '', (v) => v !== undefined && se((x) => { if (v) x.bind = v; else { delete x.bind; x.text = x.text || T('ts_text'); } }), 'ts-cb-'));
      if (!te.bind) right.push(tsField(T('ts_text'), te.text || '', (v) => se((x) => { x.text = v; }), { type: 'text' }));
      right.push(tsSwatch(T('ts_bg_color'), te.color, colors, (v) => se((x) => { x.color = v; })),
        tsSlider(T('ts_size'), Number(te.font_size) || 16, 11, 72, (v) => se((x) => { x.font_size = v; })),
        tlSeg(tlWord('weight'), [[400, T('tl_regular')], [700, T('tl_bold')], [900, T('tl_black')]], te.weight, (v) => se((x) => { x.weight = v; }), 'ts-cw-'),
        tlSeg(T('tl_align'), [['left', tlWord('left')], ['center', tlWord('center')], ['right', tlWord('right')]], te.align || 'left', (v) => se((x) => { x.align = v; }), 'ts-ca-'),
        ...tsTextFont(te, se, 'ts-cf-'));
    }
    if (te.kind === 'text') right.push(...tsTextBox(te, se, colors, 'ts-ctb-'));
    if (te.kind === 'rect') right.push(tsSwatch(T(te.shape === 'line' ? 'ts_line_color' : 'ts_fill'), te.fill, colors, (v) => se((x) => { x.fill = v; })));
    if ((te.kind === 'rect' && (!te.shape || te.shape === 'rect')) || te.kind === 'cover' || te.kind === 'image') right.push(tsSlider(T('ts_radius'), Number(te.radius) || 0, 0, 60, (v) => se((x) => { if (v) x.radius = v; else delete x.radius; })));
    if (te.kind === 'rect') right.push(...tsRectStyle(te, se, colors));
    if (te.kind === 'cover') right.push(tsFitSeg(te, se, 'ts-ccv', 'cover'),
      tsSwatch(T('tl_border'), te.border, colors, (v) => se((x) => { if (!v) { delete x.border; delete x.border_w; return; } x.border = v; if (!x.border_w) x.border_w = 2; })),
      tsSlider(T('tl_border_w'), Number(te.border_w) || 0, 0, 16, (v) => se((x) => { if (v) x.border_w = v; else { delete x.border_w; delete x.border; } })));
    if (te.kind === 'image') right.push(tsFitSeg(te, se, 'ts-cim', 'contain'));
    if (te.kind === 'image') right.push(button(T('ts_replace_image'), () => tsPickCardImage(e0.id, te.id), { icon: 'image', key: 'ts-cimg' }));
    right.push(tsSlider(T('tl_opacity'), Math.round((te.opacity === undefined ? 1 : Number(te.opacity)) * 100), 5, 100, (v) => se((x) => { if (v >= 100) delete x.opacity; else x.opacity = v / 100; })),
      tlSeg(T('ts_visible'), [[true, T('tl_on')], [false, T('tl_off')]], !te.hidden,
        (v) => v !== undefined && se((x) => { if (v) delete x.hidden; else x.hidden = true; }), 'ts-cvis-'),
      tlSeg(T('tl_when'), [['', T('tl_when_always')], ['focused', T('tl_when_focused')], ['unfocused', T('tl_when_others')]], te.visible_when || '',
        (v) => v !== undefined && se((x) => { if (v) x.visible_when = v; else delete x.visible_when; }), 'ts-cwhen-'),
      button(C(618, 'Delete'), () => set((t) => { t.template = t.template.filter((y) => y.id !== te.id); if (!t.template.length) delete t.template; TS_CARD.sel = null; }), { icon: 'trash-can', key: 'ts-cdel', cls: 'danger' }));
  }
  if (!own || !e0.template.some((x) => x.id === TS_CARD.sel)) {
    const setItem = (i, v) => set((t) => { const a = Array.isArray(t.item) ? [...t.item] : [120, 160]; a[i] = v; t.item = a; });
    right.push(h('h3', { text: T('tl_card') }), h('p', { class: 'ts-hint', text: T(own ? 'tl_cd_none' : 'tl_cd_pick') }),
      tsSlider(T('tl_card_w'), it[0], 20, 640, (v) => setItem(0, v)),
      tsSlider(T('tl_card_h'), it[1], 20, 480, (v) => setItem(1, v)));
  }
  right.push(h('p', { class: 'ts-hint', text: T('tl_card_hint') }));
  let ov = document.getElementById('ts-cardfull');
  const keep = ov ? [...ov.querySelectorAll('.ts-cf-col')].map((c) => c.scrollTop) : [];
  if (!ov) {
    ov = h('div', { id: 'ts-cardfull', class: 'ts-cardfull', role: 'dialog', 'aria-modal': 'true', tabindex: '-1' });
    ov.addEventListener('keydown', (ev) => {
      const mod = ev.ctrlKey || ev.metaKey;
      const tg = ev.target;
      const typing = tg && (tg.isContentEditable || ['INPUT', 'TEXTAREA', 'SELECT'].includes(tg.tagName));
      /* The page's own keys (Esc = Back, arrows = move between controls)
       * stay out while the editor is open. */
      if (['Escape', 'ArrowLeft', 'ArrowRight', 'ArrowUp', 'ArrowDown', 'Backspace', 'Delete'].includes(ev.key) && !typing) ev.stopPropagation();
      if ((ev.key === 'Delete' || ev.key === 'Backspace') && !typing) {
        ev.preventDefault();
        if (TS_CARD.sel) tsEdit((x) => { const l = tsOwnEls(x, TS.page).find((y) => y.id === TS.sel); if (l && l.template) { l.template = l.template.filter((y) => y.id !== TS_CARD.sel); if (!l.template.length) delete l.template; } TS_CARD.sel = null; });
        return;
      }
      if (ev.key === 'Escape') { ev.preventDefault(); ev.stopPropagation(); tsCardClose(); tsPaint(); return; }
      if (mod && ev.key.toLowerCase() === 'z' && !typing) { ev.preventDefault(); tsUndo(ev.shiftKey); return; }
      if (mod && ev.key.toLowerCase() === 'y' && !typing) { ev.preventDefault(); tsUndo(true); return; }
      const d = { ArrowLeft: [-1, 0], ArrowRight: [1, 0], ArrowUp: [0, -1], ArrowDown: [0, 1] }[ev.key];
      if (d && !typing && TS_CARD.sel && TS_CARD.nudge) { ev.preventDefault(); TS_CARD.nudge(d[0] * (ev.shiftKey ? 5 : 0.5), d[1] * (ev.shiftKey ? 5 : 0.5)); }
    });
    document.body.append(ov);
  }
  const sel = (e0.template || []).find((x) => x.id === TS_CARD.sel);
  TS_CARD.nudge = sel ? (dx, dy) => setEl(sel.id, (x) => {
    const pc = (v, full) => (typeof v === 'string' && /%$/.test(v) ? parseFloat(v) : Number(v || 0) / full * 100);
    const r1 = (v) => Math.round(v * 10) / 10 + '%';
    x.pos = [r1(pc(x.pos && x.pos[0], it[0]) + dx), r1(pc(x.pos && x.pos[1], it[1]) + dy)];
    if (!x.size) x.size = ['50%', '50%'];
  }) : null;
  document.body.classList.add('ts-cf-open');
  ov.replaceChildren(
    h('div', { class: 'ts-cf-head' }, h('h2', { text: T('tl_cd_full') + ' · ' + tsListName(e0) }),
      button(T('tl_cd_done'), () => { tsCardClose(); tsPaint(); }, { icon: 'check', key: 'ts-cd-done', cls: 'primary' })),
    h('div', { class: 'ts-cf-body' },
      h('aside', { class: 'ts-cf-col ts-cf-left' }, ...left),
      h('div', { class: 'ts-cf-col ts-cf-center' }, ...center),
      h('aside', { class: 'ts-cf-col ts-cf-right' }, ...(sel ? [h('h3', { text: tsCardPieceName(sel) })] : []), ...right)));
  ov.querySelectorAll('.ts-cf-col').forEach((c, i) => { if (keep[i]) c.scrollTop = keep[i]; });
  if (!ov.contains(document.activeElement)) ov.focus({ preventScroll: true });
}

/* A picture for a card piece, uploaded into the theme's img/. */
function tsPickCardImage(listId, elId) {
  const input = h('input', { type: 'file', accept: '.png,.jpg,.jpeg' });
  input.addEventListener('change', async () => {
    const f = input.files[0];
    if (!f) return;
    const name = tsFileName('img/' + (f.name.toLowerCase().replace(/\.[a-z]+$/, '').replace(/[^a-z0-9]+/g, '-').replace(/^-+|-+$/g, '').slice(0, 40) || 'picture'), /\.png$/i.test(f.name) ? 'png' : 'jpg');
    try {
      await upload(THEMES_EDIT + '/' + TS.id, f, { name, replace: true, mkdirs: true });
    } catch (e) { toast(T('upload_failed', f.name), reason(e.code), true); return; }
    tsEdit((x) => {
      const l = tsOwnEls(x, TS.page).find((y) => y.id === listId);
      const te = l && (l.template || []).find((y) => y.id === elId);
      if (te) te.image = name;
    });
  });
  input.click();
}

/* A page keeps at least one list or, on Game Details, its actions; a
 * Home list goes only while another one stays. */
function tsCanDelete(o, e) {
  const els = tsScreen(o, TS.page).els;
  if (!e) return false;
  if (tsEssential(e) && els.filter(tsEssential).length < 2) return false;
  if (e.kind === 'list' && (TS.page !== 'home' || els.filter((x) => x.kind === 'list').length < 2)) return false;
  return true;
}

/* Why a part cannot be removed: Home's last list, or the part a page
 * shows its content in. */
function tsWhyKept(o, e) {
  return e && e.kind === 'list' && TS.page === 'home' ? 'ts_del_last' : 'ts_del_needed';
}

function tsDelete() {
  tsEdit((x) => {
    const list = tsOwnEls(x, TS.page);
    for (const id of tsSelIds()) {
      const i = list.findIndex((y) => y.id === id);
      if (i < 0 || !tsCanDelete(x, list[i])) continue;
      list.splice(i, 1);
      for (const c of Object.keys(x.overrides || {})) if (x.overrides[c]) delete x.overrides[c][id];
    }
    tsSelect(null);
  });
}

const TS_STYLES = [
  ['list_row', 'te_rows', [['card', 'te_card'], ['flat', 'te_flat'], ['pill', 'te_pill']]],
  ['focus', 'te_focus', [['ring', 'te_ring'], ['border', 'te_border']]],
  ['top_bar', 'te_topbar', [['default', '#303'], ['minimal', 'te_minimal']]],
  ['toggle', 'te_switches', [['switch', 'te_switch'], ['square', '#1462']]],
  ['slider', 'te_sliders', [['line', 'te_line'], ['thin', 'te_thin']]],
  ['user_picker', '#277', [['carousel', 'te_carousel'], ['list', '#1529'], ['grid', 'te_grid']]],
  ['toast', 'te_notifications', [['pill', 'te_pill'], ['card', 'te_card']]],
];

function tsLabel(key) { return key.startsWith('#') ? C(Number(key.slice(1))) : T(key); }

function tsThemePanel(o, colors) {
  const setColor = (token) => (v) => tsEdit((x) => { teMood(x).colors[token] = tsColor(v, colors) || v; });
  return [
    h('h3', { text: T('te_colors') }),
    h('div', { class: 'ts-palette' }, ...[
      ['accent', T('te_accent')], ['background', T('te_background')], ['surface', T('te_panels')],
      ['text', T('te_text')], ['focus-fill', T('te_focus_fill')],
    ].map(([tok, label]) => {
      const input = h('input', { type: 'color', value: (colors[tok] || '#000000').slice(0, 7), 'aria-label': label });
      input.addEventListener('change', () => setColor(tok)(input.value));
      return h('label', { class: 'ts-chip' }, h('i', { style: `background:${colors[tok]}` }, input), h('span', { text: label }));
    })),
    ...tsBackgroundPanel(o, colors),
    ...tsStylesPanel(o)];
}

/* The background: a colour, a gradient or a picture. */
/* A new background style keeps the pictures given per system. */
function tsKeepSystems(x) {
  const b = x.components && x.components.background;
  return b && b.systems ? { systems: b.systems } : {};
}

function tsBackgroundPanel(o, colors) {
  const bg = (o.components && o.components.background) || {};
  const nodes = [
    h('h3', { text: T('te_bgimage') }),
    h('div', { class: 'ts-row' },
      button(T('ts_bg_color'), () => tsEdit((x) => { x.components = x.components || {}; x.components.background = { ...tsKeepSystems(x), variant: 'solid' }; }), { cls: bg.variant === 'solid' ? 'primary' : '', key: 'ts-bg-solid' }),
      button(T('ts_bg_gradient'), () => tsEdit((x) => { x.components = x.components || {}; x.components.background = { ...tsKeepSystems(x), variant: 'gradient', from: 'background', to: 'surface', angle: 180 }; }), { cls: bg.variant === 'gradient' ? 'primary' : '', key: 'ts-bg-grad' }),
      button(T('ts_image'), async () => {
        const input = h('input', { type: 'file', accept: '.png,.jpg,.jpeg' });
        input.addEventListener('change', async () => {
          const f = input.files[0];
          if (!f) return;
          const name = tsFileName('img/background', /\.png$/i.test(f.name) ? 'png' : 'jpg');
          try { await upload(THEMES_EDIT + '/' + TS.id, f, { name, replace: true, mkdirs: true }); } catch (e) { toast(T('upload_failed', f.name), reason(e.code), true); return; }
          tsEdit((x) => { x.components = x.components || {}; x.components.background = { ...tsKeepSystems(x), variant: 'image', image: name }; });
        });
        input.click();
      }, { cls: bg.variant === 'image' ? 'primary' : '', icon: 'image', key: 'ts-bg-img' })),
  ];
  if (bg.variant === 'gradient') {
    nodes.push(tsSwatch(T('ts_from'), bg.from, colors, (v) => tsEdit((x) => { x.components.background.from = v; }), false));
    nodes.push(tsSwatch(T('ts_to'), bg.to, colors, (v) => tsEdit((x) => { x.components.background.to = v; }), false));
    nodes.push(tsSlider(T('ts_rotation'), Number(bg.angle) || 180, 0, 360, (v) => tsEdit((x) => { x.components.background.angle = v; })));
  }
  if (bg.variant === 'image') {
    nodes.push(tsSlider(T('ts_dim'), Math.round((Number(bg.dim) || 0) * 100), 0, 80, (v) => tsEdit((x) => { x.components.background.dim = v / 100; })));
  }
  return nodes;
}

/* One look per component, in a click. */
function tsStylesPanel(o) {
  const nodes = [h('h3', { text: T('te_style') })];
  for (const [comp, key, opts] of TS_STYLES) {
    const cur = (o.components && o.components[comp] && o.components[comp].variant) || '';
    nodes.push(h('div', { class: 'ts-style' }, h('span', { text: tsLabel(key) }),
      h('div', { class: 'ts-seg' }, ...opts.map(([v, lk]) => h('button', {
        type: 'button', class: cur === v ? 'on' : '', text: tsLabel(lk), data: { key: 'ts-s-' + comp + v },
        on: { click: () => tsEdit((x) => {
          x.components = x.components || {};
          const c = { ...(x.components[comp] || {}) };
          if (c.variant === v) delete c.variant; else c.variant = v;
          if (Object.keys(c).length) x.components[comp] = c; else delete x.components[comp];
        }) },
      })))));
  }
  return nodes;
}

function tsLayers(o) {
  const { els } = tsScreen(o, TS.page);
  const items = els.map((e, i) => h('div', {
    class: 'ts-layer' + (tsSelIds().includes(e.id) ? ' on' : ''), data: { key: 'ts-l-' + e.id },
    on: { click: (ev) => { TL.part = null; tsSelect(e.id, ev.shiftKey || ev.ctrlKey || ev.metaKey); tsPaint(); } },
  },
  icon(e.kind === 'list' ? 'gamepad' : (tsKindOf(e) || { icon: 'layer-group' }).icon),
  h('span', { text: e.kind === 'list' ? tsListName(e) : e.kind === 'hint' ? tlWord(e.bind || 'confirm') : e.text || (tsKindOf(e) ? tsKindOf(e).label() : e.id) }),
  h('i', { class: 'ts-acts' },
  tsCanDelete(o, e) ? h('button', { type: 'button', class: 'ts-mini ts-eye' + (e.hidden ? ' off' : ''), title: T('ts_visible'), data: { key: 'ts-eye-' + e.id },
    on: { click: (ev) => { ev.stopPropagation(); tsEdit((x) => { const t = tsOwnEls(x, TS.page).find((y) => y.id === e.id); if (t) { if (t.hidden) delete t.hidden; else t.hidden = true; } }); } } }, e.hidden ? '○' : '◉') : null,
  e.kind === 'list' ? null : h('button', { type: 'button', class: 'ts-mini', title: C(618, 'Delete'), on: { click: (ev) => { ev.stopPropagation(); tsSelect(e.id); tsDelete(); } } }, '✕'),
  h('button', { type: 'button', class: 'ts-mini ts-lock' + (tsLocked(e.id) ? ' on' : ''), title: T(tsLocked(e.id) ? 'ts_unlock' : 'ts_lock'), 'aria-pressed': tsLocked(e.id) ? 'true' : 'false', data: { key: 'ts-lk-' + e.id },
    on: { click: (ev) => { ev.stopPropagation(); tsLock([e.id], !tsLocked(e.id)); } } }, icon('lock')),
  h('button', { type: 'button', class: 'ts-mini', title: T('ts_forward'), disabled: i === els.length - 1, on: { click: (ev) => { ev.stopPropagation(); tsMove(e.id, 1); } } }, '▲'),
  h('button', { type: 'button', class: 'ts-mini', title: T('ts_backward'), disabled: i === 0, on: { click: (ev) => { ev.stopPropagation(); tsMove(e.id, -1); } } }, '▼'))));
  return [h('h3', { text: T('ts_layers') }), h('div', { class: 'ts-layers' }, ...items.reverse()),
    h('div', { class: 'ts-hint', text: T('ts_layers_hint') })];
}

function tsMove(id, d) {
  tsEdit((x) => {
    const list = tsOwnEls(x, TS.page);
    const i = list.findIndex((y) => y.id === id);
    const j = i + d;
    if (i < 0 || j < 0 || j >= list.length) return;
    [list[i], list[j]] = [list[j], list[i]];
  });
}

/* ------------------------------------------------------------- shell */

let tsStatusBox = null;
function tsPaintStatus() { if (tsStatusBox) tsStatusBox.paint(); tsPaintIssues(); }

function tsPaint() {
  const root = TS.root;
  /* The full card editor lives as long as its list's panel is drawn. */
  if (TS_CARD.full) {
    TS_CARD.seen = false;
    setTimeout(() => { if (TS_CARD.full && !TS_CARD.seen) tsCardClose(); }, 0);
  }
  if (!root || !root.isConnected) return;
  /* The console's own screen ("Try on the Console", themelive.js). */
  if (TL.mode === 'live') { tlPaint(); return; }
  const sc = tsSceneOf(TS.scene);
  root.querySelectorAll('.ts-page').forEach((b) => b.classList.toggle('on', b.dataset.scene === sc.id));
  root.querySelector('.ts-scene-now').textContent = sc.label();
  root.querySelectorAll('.ts-classes').forEach((n) => { n.hidden = sc.kind !== 'layout'; });
  root.querySelector('.ts-zoom b').textContent = Math.round((TS.zoom || 1) * 100) + '%';
  root.classList.toggle('ts-zoomed', sc.kind === 'layout' && TS.zoom > 1);
  root.querySelector('.ts-undo').disabled = !TS.undo.length;
  root.querySelector('.ts-redo').disabled = !TS.redo.length;
  if (sc.kind !== 'layout') TS.play = null;
  root.querySelector('.ts-cbar').hidden = sc.kind !== 'layout';
  tsPaintCanvasBar(root);
  const o = tsVDoc();
  const colors = tsColors(o);
  setTimeout(tsPaintIssues, 0);
  if (sc.kind === 'style') { tsPaintStyle(root, sc, o, colors); return; }
  if (sc.kind === 'general') { tsPaintGeneral(root, sc, o, colors); return; }
  TS.page = sc.id;
  const view = root.querySelector('.ts-view');
  const [W, H] = TS_CLASSES[TS.cls];
  const avail = Math.max(240, view.clientWidth - 24);
  const wide = document.body.classList.contains('ts-wide');
  const k = Math.min(avail / W, Math.max(240, wide ? window.innerHeight - 290 : window.innerHeight * 0.62) / H, 2) * (TS.zoom || 1);
  const at = [view.scrollLeft, view.scrollTop];
  const stage = h('div', { class: 'ts-stage' + (TS.peek ? ' peek' : ''), tabindex: '0', 'aria-label': T('ts_canvas') });
  const info = tsDraw(stage, TS.cls, k, true);
  const sel = info.rects.find((x) => x.id === TS.sel);
  if (sel && tsSelIds().length === 1 && !tsLocked(TS.sel)) tsHandles(stage, sel.r, k);
  tsInteract(stage, info, k);
  /* Library entries are dropped where they should go. */
  stage.addEventListener('dragover', (ev) => { if (TS.dragItem) { ev.preventDefault(); ev.dataTransfer.dropEffect = 'copy'; stage.classList.add('drop'); } });
  stage.addEventListener('dragleave', () => stage.classList.remove('drop'));
  stage.addEventListener('drop', (ev) => {
    ev.preventDefault();
    stage.classList.remove('drop');
    const it = TS.dragItem;
    TS.dragItem = null;
    if (!it) return;
    const b = stage.getBoundingClientRect();
    tsDrop(it, { x: (ev.clientX - b.left) / k, y: (ev.clientY - b.top) / k });
  });
  if (TS.peek) stage.append(h('span', { class: 'ts-peek', text: T('ts_before') }));
  stage.addEventListener('keydown', (ev) => {
    if (ev.target !== stage) return;
    const mod = ev.ctrlKey || ev.metaKey;
    if (mod && ev.key.toLowerCase() === 'z') { ev.preventDefault(); ev.stopPropagation(); tsUndo(ev.shiftKey); return; }
    if (mod && ev.key.toLowerCase() === 'y') { ev.preventDefault(); ev.stopPropagation(); tsUndo(true); return; }
    if (!sel) return;
    const step = ev.shiftKey ? 10 : 1;
    const d = { ArrowLeft: [-step, 0], ArrowRight: [step, 0], ArrowUp: [0, -step], ArrowDown: [0, step] }[ev.key];
    if (d) { ev.preventDefault(); ev.stopPropagation(); tsNudge(d[0], d[1]); return; }
    if (ev.key === 'Delete' || ev.key === 'Backspace') { ev.preventDefault(); ev.stopPropagation(); tsDelete(); return; }
    if (ev.key === 'Escape') { ev.stopPropagation(); tsSelect(null); tsPaint(); }
  });
  const hadFocus = document.activeElement && document.activeElement.classList.contains('ts-stage');
  view.replaceChildren(h('div', { class: 'ts-stagewrap' }, stage));
  [view.scrollLeft, view.scrollTop] = at;
  if (hadFocus || TS.play && !typing(document.activeElement)) stage.focus({ preventScroll: true });
  /* the other screen shapes, small */
  const minis = root.querySelector('.ts-minis');
  minis.replaceChildren(...Object.keys(TS_CLASSES).map((c) => {
    const [w, hh] = TS_CLASSES[c];
    const kk = 150 / Math.max(w, hh * 1.2);
    const st = h('div', { class: 'ts-stage mini' });
    tsDraw(st, c, kk, false);
    return h('button', { type: 'button', class: 'ts-mini-shot' + (c === TS.cls ? ' on' : ''), data: { key: 'ts-c-' + c },
      on: { click: () => tsPickShape(c) } }, st, h('span', { text: c + ' · ' + w + '×' + hh }));
  }));
  root.querySelectorAll('.ts-classes button').forEach((b) => {
    b.classList.toggle('on', b.dataset.cls === TS.cls);
    b.classList.toggle('mine', b.dataset.cls === TS.console);
    b.title = TS_CLASSES[b.dataset.cls].join('×') + (b.dataset.cls === TS.console ? ' · ' + C(1037, 'This Console') : '');
  });
  root.querySelector('.ts-left').replaceChildren(...tsLeft(tsLibrary(o, info.free), tsLayers(o)));
  let panel = null;
  if (tsSelIds().length > 1) panel = tsMultiPanel(o);
  else if (TS.sel) panel = tlElementPanel(o, colors);
  else if (TL.part) panel = tlPartPanel(o, colors);
  root.querySelector('.ts-right').replaceChildren(...tsFold(panel || tsScenePanel(o, sc)));
}

/* Sync with the console: on, every change goes to the console as it is
 * made (the console shows it); off, changes wait on this page for Send
 * (remembered by the browser). */
const TS_SYNC_KEY = 'nuubos.studio.sync';
function tsSyncOn() {
  try { return localStorage.getItem(TS_SYNC_KEY) !== 'off'; } catch (e) { return true; }
}
function tsHold() { return !!(TS.root && TS.root.isConnected && !tsSyncOn()); }
function tsSend() { if (TE.pending) teSchedule(TE.render, true); }
function tsSetSync(on) {
  try { localStorage.setItem(TS_SYNC_KEY, on ? 'on' : 'off'); } catch (e) { /* stays for this visit */ }
  if (on) tsSend();
  tsPaintSync();
}
function tsPaintSync() {
  if (!TS.root) return;
  const on = tsSyncOn();
  const b = TS.root.querySelector('.ts-sync');
  if (b) { b.classList.toggle('on', on); b.setAttribute('aria-pressed', on ? 'true' : 'false'); b.title = T(on ? 'ts_sync_on_hint' : 'ts_sync_off_hint'); }
  const send = TS.root.querySelector('.ts-send');
  if (send) send.hidden = on || !TE.pending;
}
window.addEventListener('beforeunload', (ev) => { if (TE.pending) { ev.preventDefault(); ev.returnValue = ''; } });
/* The full screen is the Studio's only. */
window.addEventListener('hashchange', () => { if (!/^#\/themes\/./.test(location.hash)) document.body.classList.remove('ts-wide'); else if (tsStored('wide') === 'on') document.body.classList.add('ts-wide'); });
/* Leaving the Studio sends what waits (as it was held: the next page may
 * load another theme into TE). */
window.addEventListener('hashchange', () => {
  if (TS_CARD.full) tsCardClose();
  if (!TE.pending || !TE.held || location.hash.includes('/themes/' + TE.held.id)) return;
  const held = TE.held;
  TE.pending = false;
  TE.held = null;
  act('theme.edit', held, { quiet: true }).catch(() => {});
});

function tsScene(id) {
  TS.scene = id;
  tsSelect(null);
  TL.part = null;
  if (tsSceneOf(id).kind === 'layout') TS.page = id;
  tsPaint();
}

function themeStudio(id) {
  if (TS.id !== id || !TS.root) {
    Object.assign(TS, { id, page: 'home', scene: 'home', sel: null, undo: [], redo: [], start: TE.json, peek: null, play: null, at: {}, openScope: '' });
    TS.multi.clear();
    TS.zoom = 1;
    document.body.classList.toggle('ts-wide', tsStored('wide') === 'on');
    const scenes = h('details', { class: 'ts-scenepick' },
      h('summary', { 'data-key': 'ts-scenes', title: T('ts_page_home') }, icon('layer-group'), h('b', { class: 'ts-scene-now' }), icon('chevron-down')),
      h('div', { class: 'ts-pages' }, ...TS_SCENES.map((s) => h('button', {
        type: 'button', class: 'ts-page' + (s.kind === 'general' ? ' general' : ''), data: { scene: s.id, key: 'ts-sc-' + s.id }, text: s.label(),
        on: { click: () => { scenes.open = false; tsScene(s.id); } } }))));
    const item = (label, ic, key, fn, cls) => h('button', { type: 'button', class: 'ts-page ' + (cls || ''), data: { key }, on: { click: () => { more.open = false; fn(); } } }, icon(ic), h('span', { text: label }));
    /* What concerns the whole theme, by name, behind one button. */
    const more = h('details', { class: 'ts-scenepick ts-more' },
      h('summary', { 'data-key': 'ts-more', title: C(194, 'Theme'), 'aria-label': C(194, 'Theme') }, icon('ellipsis-vertical')),
      h('div', { class: 'ts-pages' },
        item(C(523, 'Details'), 'pen', 'ts-info', () => tsInfo().catch(() => {})),
        item(T('ts_versions'), 'clock', 'ts-versions', tsVersions),
        item(T('te_export'), 'download', 'te-export', () => tsExport().catch(() => {})),
        item(T('te_code'), 'file', 'te-tab-code', () => { TE.tab = 'code'; refresh(); }),
        item(T('ts_guide_title'), 'circle-info', 'ts-guide', () => tsGuide(true), 'ts-help')));
    const tool = (cls, title, ic, key, fn) => h('button', { type: 'button', class: 'ts-icon ' + cls, title, 'aria-label': title, data: { key }, on: { click: fn } }, ic);
    TS.root = h('div', { class: 'ts' + (TL.mode === 'live' ? ' tl-live' : '') },
      h('div', { class: 'ts-top' },
        scenes,
        h('div', { class: 'ts-seg ts-classes', role: 'group', 'aria-label': T('ts_shape') }, ...Object.keys(TS_CLASSES).map((c) => h('button', {
          type: 'button', text: c, data: { cls: c, key: 'ts-cls-' + c }, title: TS_CLASSES[c].join('×'),
          on: { click: () => tsPickShape(c) } }))),
        tool('ts-undo', T('ts_undo') + ' (Ctrl+Z)', icon('rotate-left'), 'ts-undo', () => tsUndo(false)),
        tool('ts-redo', T('ts_redo') + ' (Ctrl+Y)', icon('rotate-left', 'flip'), 'ts-redo', () => tsUndo(true)),
        h('span', { style: 'flex:1' }),
        h('details', { class: 'ts-scenepick ts-issues', hidden: true }, h('summary', { 'data-key': 'ts-issues', title: T('ti_title'), 'aria-label': T('ti_title') }, icon('triangle-exclamation'), h('b', {})), h('div', { class: 'ts-pages' })),
        tsStatusBox ? tsStatusBox.box : null,
        h('button', { type: 'button', class: 'ts-sync', 'aria-label': T('ts_sync'), data: { key: 'ts-sync' }, on: { click: () => tsSetSync(!tsSyncOn()) } },
          icon('rotate'), h('span', { text: T('ts_sync') })),
        button(T('ts_send'), () => tsSend(), { icon: 'check', key: 'ts-send', cls: 'ts-send primary' }),
        more,
        tool('ts-widebtn', C(530, 'Full Screen'), icon('expand'), 'ts-wide', () => tsWide(!document.body.classList.contains('ts-wide'))),
        button(T('ts_try'), () => { tsSend(); tlMode('live'); }, { icon: 'tv', key: 'tl-mode-live', cls: 'ts-try' }),
        button(T('ts_back_canvas'), () => tlMode('shapes'), { icon: 'pen', key: 'tl-mode-shapes', cls: 'ts-back primary' })),
      h('div', { class: 'ts-body' },
        h('aside', { class: 'ts-left' }),
        h('div', { class: 'ts-center' }, h('div', { class: 'ts-view' }), tsCanvasBar(), h('div', { class: 'ts-minis' })),
        h('aside', { class: 'ts-right' })));
    if (!TS.listening) {
    TS.listening = true;
    window.addEventListener('resize', () => tsRepaint());
    document.addEventListener('pointerdown', (ev) => { if (TS.root) TS.root.querySelectorAll('.ts-scenepick[open]').forEach((d) => { if (!d.contains(ev.target)) d.open = false; }); });
    /* Canc / Backspace deletes the chosen element wherever the focus is
     * (the user could not find how), except while typing in a field. */
    document.addEventListener('keydown', (ev) => {
      if (!TS.root || !TS.root.isConnected || !TS.sel || (ev.key !== 'Delete' && ev.key !== 'Backspace')) return;
      const t = ev.target;
      if (t && (t.isContentEditable || ['INPUT', 'TEXTAREA', 'SELECT'].includes(t.tagName))) return;
      ev.preventDefault();
      if (typeof TS_CARD !== 'undefined' && TS_CARD.sel) {
        tsEdit((x) => { const l = tsOwnEls(x, TS.page).find((y) => y.id === TS.sel); if (l && l.template) { l.template = l.template.filter((y) => y.id !== TS_CARD.sel); if (!l.template.length) delete l.template; } TS_CARD.sel = null; });
        return;
      }
      tsDelete();
    });
    }
    setTimeout(() => tsGuide(false), 0);
    tsConsoleShape();
    tsLoadGames();
  }
  /* A fresh picture each time the studio is put on the page (not on the
   * re-renders while it is shown): the console may have moved since. */
  if (!TS.root.isConnected && TL.mode === 'live') setTimeout(() => tlRefresh(0), 0);
  setTimeout(tsPaintSync, 0);
  /* The status line is made again with the page. */
  const st = TS.root.querySelector('.te-status');
  if (st && tsStatusBox && st !== tsStatusBox.box) st.replaceWith(tsStatusBox.box);
  if (TS.wantScene) {
    TS.scene = tsSceneOf(TS.wantScene).id;
    if (tsSceneOf(TS.scene).kind === 'layout') TS.page = TS.scene;
    TS.wantScene = null;
  }
  TS.root.classList.toggle('tl-live', TL.mode === 'live');
  setTimeout(tsPaint, 0);
  return TS.root;
}

async function tsLoadBase(o) {
  const baseId = o && o.extends ? o.extends : 'nuubos';
  if (TS.baseId === baseId && TS.base) return;
  TS.baseId = baseId;
  try {
    const src = await get('theme_source', { id: baseId });
    TS.base = JSON.parse(src.json);
  } catch (e) { TS.base = {}; }
}
