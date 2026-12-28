'use strict';
/* Theme Studio, live (docs/dev/theming.md "Theme Studio, live"): the
 * canvas is the console's own screen, taken after every change
 * (nuubos-admind studio.view: screenshot + the map of its themeable parts
 * from nuubUI). Any part can be clicked: every part of the same kind is
 * outlined and the inspector shows that component's settings and the
 * colours it uses. Free-layout elements are moved and resized right on the
 * picture. The remote drives the console to any screen (inputd TAP), so
 * every screen (Home, a system's games, Game Details, Settings, Quick
 * Menu, login) is styled where it is seen. The schematic editor of all
 * four screen shapes stays as the "All Shapes" mode (themestudio.js). */

const TL = {
  mode: 'shapes', map: null, stamp: 0, busy: false, offline: false, part: null, idx: -1, hover: null,
  timer: null, queued: false, cls: null, drag: null,
};

/* What a component of theme.json offers (the compiler's checks). */
/* Fields that change nothing in the part's current setup, left out of
 * its panel (a pill toast has round ends, a frame's stacking needs a
 * frame, ...). */
const TL_HIDE = {
  toast: { radius: (c) => (c.variant || 'pill') === 'pill' },
  osd: { radius: (c) => c.variant === 'pill' || c.variant === 'bar', border: (c) => c.variant === 'bar', border_w: (c) => c.variant === 'bar' },
  game_card: { frame_on_top: (c) => !c.frame, window: (c) => !c.frame, ink_width: (c) => !c.ink, offset: (c) => !c.ink || !!c.frame,
    caption_fill: (c) => !c.caption, caption_ink: (c) => !c.caption, tilt: (c) => !c.caption && !c.sticker },
  list_row: { radius: (c) => c.variant === 'pill' || c.variant === 'flat' },
  section_title: { decoration_color: (c) => !c.decoration || c.decoration === 'none' },
  toggle: { knob_size: (c) => c.variant === 'checkbox' || c.variant === 'radio', knob_off_size: (c) => c.variant === 'checkbox' || c.variant === 'radio',
    width: (c) => c.variant === 'checkbox' || c.variant === 'radio' },
  slider: { knob: (c) => c.knob_shape === 'none', knob_size: (c) => c.knob_shape === 'none', knob_border: (c) => c.knob_shape === 'none', knob_border_w: (c) => c.knob_shape === 'none' },
};
const TL_SCHEMA = {
  game_card: [['radius', 'corner'], ['ink', 'color'], ['ink_width', 'num', 0, 8, 1], ['offset', 'num', 0, 12, 1],
    ['texture', 'image'], ['caption', 'bool'], ['caption_fill', 'color'], ['caption_ink', 'color'], ['sticker', 'image'],
    ['tilt', 'num', -6, 6, 1], ['frame', 'image'], ['window', 'window'], ['frame_on_top', 'bool'], ['lift', 'num', -24, 24, 1],
    ['aspect', 'aspect']],
  focus: [['variant', 'enum', ['ring', 'border']], ['color', 'color'], ['width', 'num', 1, 8, 1]],
  list_row: [['variant', 'enum', ['card', 'flat', 'pill']], ['radius', 'corner'], ['fill', 'color'], ['focus_fill', 'color'],
    ['text', 'color'], ['focus_text', 'color'], ['detail', 'color'], ['value', 'color'], ['border', 'color'],
    ['border_w', 'num', 0, 6, 1], ['size', 'num', 12, 24, 1, 17], ['weight', 'num', 300, 900, 100, 400], ['font', 'enum', ['ui', 'title']],
    ['separator', 'color'], ['uppercase', 'bool']],
  chevron: [['variant', 'enum', ['arrow', 'triangle', 'plus', 'none']], ['color', 'color'], ['size', 'num', 12, 32, 1, 22]],
  section_title: [['size', 'num', 11, 20, 1], ['weight', 'num', 300, 900, 100], ['uppercase', 'bool'], ['color', 'color'], ['fill', 'color'],
    ['font', 'enum', ['ui', 'title']], ['decoration', 'enum', ['none', 'line', 'underline']], ['decoration_color', 'color'],
    ['letter_spacing', 'num', 0, 4, 1, 0]],
  button: [['radius', 'corner'], ['fill', 'color'], ['focus_fill', 'color'], ['text', 'color'], ['focus_text', 'color'],
    ['border', 'color'], ['border_w', 'num', 0, 6, 1], ['weight', 'num', 300, 900, 100, 600], ['font', 'enum', ['ui', 'title']],
    ['size', 'num', 12, 22, 1, 16], ['uppercase', 'bool'], ['shadow', 'num', 0, 12, 1, 0]],
  toggle: [['variant', 'enum', ['switch', 'square', 'checkbox', 'radio']], ['color', 'color'], ['off', 'color'], ['knob', 'color'], ['knob_off', 'color'],
    ['width', 'num', 28, 80, 1, 44], ['height', 'num', 14, 40, 1, 24], ['knob_size', 'num', 4, 36, 1, 18], ['knob_off_size', 'num', 4, 36, 1, 12],
    ['border', 'color'], ['border_w', 'num', 0, 4, 1, 2], ['icon', 'enum', ['none', 'check', 'dot']], ['shadow', 'num', 0, 8, 1, 0]],
  slider: [['variant', 'enum', ['line', 'thin']], ['color', 'color'], ['track', 'color'], ['knob', 'color'],
    ['knob_shape', 'enum', ['bar', 'round', 'square', 'none']], ['thickness', 'num', 2, 14, 1, 4],
    ['knob_size', 'num', 6, 32, 1, 14], ['radius', 'num', 0, 12, 1, 4], ['knob_border', 'color'], ['knob_border_w', 'num', 0, 4, 1, 0]],
  popup: [['radius', 'corner'], ['fill', 'color'], ['border', 'color'], ['border_w', 'num', 0, 6, 1]],
  toast: [['variant', 'enum', ['pill', 'card']], ['radius', 'corner'], ['fill', 'color'], ['text', 'color'],
    ['border', 'color'], ['border_w', 'num', 0, 6, 1],
    ['icon', 'enum', ['round', 'square', 'none']],
    ['position', 'enum', ['top_left', 'top_center', 'top_right', 'bottom_left', 'bottom_center', 'bottom_right']]],
  quick_menu: [['variant', 'enum', ['panel', 'sheet']], ['side', 'enum', ['left', 'right']], ['radius', 'corner'], ['fill', 'color'], ['border', 'color'], ['border_w', 'num', 0, 6, 1]],
  settings_menu: [['radius', 'corner'], ['fill', 'color'], ['focus_fill', 'color'], ['text', 'color'], ['focus_text', 'color'],
    ['font', 'enum', ['ui', 'title']]],
  page_title: [['color', 'color'], ['size', 'num', 18, 36, 1, 26], ['weight', 'num', 300, 900, 100, 700], ['font', 'enum', ['ui', 'title']]],
  app_page: [['variant', 'enum', ['gradient', 'solid', 'none']], ['color', 'color']],
  osd: [['variant', 'enum', ['card', 'pill', 'bar']], ['position', 'enum', ['bottom', 'top', 'center']], ['radius', 'corner'],
    ['fill', 'color'], ['text', 'color'], ['border', 'color'], ['border_w', 'num', 0, 6, 1]],
  keyboard: [['radius', 'corner'], ['fill', 'color'], ['key', 'color'], ['key_focus', 'color'], ['text', 'color']],
  user_picker: [['variant', 'enum', ['carousel', 'list', 'grid']], ['avatar', 'enum', ['rounded', 'circle', 'square']],
    ['radius', 'corner'], ['fill', 'color'], ['focus_fill', 'color']],
  top_bar: [['variant', 'enum', ['default', 'minimal']], ['zones', 'zones'], ['text', 'color'], ['size', 'num', 12, 28, 1, 19],
    ['weight', 'num', 300, 900, 100, 500], ['font', 'enum', ['ui', 'title']], ['uppercase', 'bool']],
  bottom_bar: [['variant', 'enum', ['default', 'minimal']], ['zones', 'zones'], ['text', 'color'], ['size', 'num', 11, 24, 1, 16],
    ['weight', 'num', 300, 900, 100, 500], ['font', 'enum', ['ui', 'title']], ['uppercase', 'bool'], ['show', 'enum', ['both', 'icon', 'label']]],
};
/* The colours each part is drawn with (Mood tokens). */
const TL_TOKENS = {
  background: ['background'], game_card: ['surface', 'accent', 'text'], focus: ['accent-light', 'focus-fill'],
  list_row: ['surface', 'text', 'text-secondary', 'focus-fill', 'accent-text'], chevron: ['text-dim'],
  section_title: ['text-secondary'], button: ['accent', 'accent-text', 'surface'], toggle: ['accent', 'border'],
  slider: ['accent', 'border'], popup: ['surface', 'text'], toast: ['surface', 'text'], quick_menu: ['surface', 'text'],
  user_picker: ['surface', 'text', 'avatar-fill'], top_bar: ['text', 'text-secondary', 'success', 'danger'],
  bottom_bar: ['text-secondary', 'accent'], panel: ['surface', 'text', 'text-secondary'],
  chip: ['accent-muted', 'accent-text', 'border-soft', 'notice'],
  settings_menu: ['surface', 'text-secondary', 'focus-fill'], page_title: ['text'], app_page: ['accent'],
  osd: ['surface', 'text', 'accent'], keyboard: ['surface', 'text', 'accent'],
};
const TL_ALL_TOKENS = ['accent', 'accent-light', 'accent-muted', 'accent-text', 'focus-fill', 'text', 'text-secondary',
  'text-dim', 'text-faint', 'text-disabled', 'background', 'surface', 'border', 'border-soft', 'warning', 'success',
  'danger', 'notice', 'dimmed', 'avatar-fill'];
const TL_BAR_ITEMS = {
  top_bar: ['user', 'clock', 'controllers', 'audio', 'wifi', 'battery', 'battery_percent'],
  bottom_bar: ['confirm', 'details', 'back', 'find', 'settings', 'menu'],
};
const TL_BAR_START = {
  top_bar: { left: ['user'], center: ['clock'], right: ['controllers', 'wifi', 'battery'] },
  bottom_bar: { left: ['confirm', 'back'], center: [], right: ['find', 'settings', 'menu'] },
};
const TL_COMMON = new Set(['variant', 'zones', 'radius', 'fill', 'focus_fill', 'color', 'text', 'size', 'font', 'position', 'side', 'show', 'avatar', 'width', 'caption', 'frame']);
const TL_CORNERS = ['tiny', 'small', 'medium', 'large', 'huge'];
const TL_SOUNDS = ['navigation', 'select', 'back', 'error', 'launch', 'quick-settings', 'screenshot'];
const TL_HOME_ROWS = ['recent', 'systems', 'collections', 'apps'];

/* Labels: theme.json words to the page's strings. */
const TL_WORDS = {
  card: 'te_card', flat: 'te_flat', pill: 'te_pill', ring: 'te_ring', border: 'te_border', default: 'tl_default',
  minimal: 'te_minimal', switch: 'te_switch', square: 'tl_square', line: 'te_line', thin: 'te_thin',
  carousel: 'te_carousel', list: 'tl_list', grid: 'te_grid', arrow: 'tl_arrow', triangle: 'tl_triangle', plus: 'tl_plus',
  none: 'tl_none', round: 'tl_round', circle: 'tl_circle', rounded: 'tl_rounded', top_left: 'tl_top_left',
  top_center: 'tl_top_center', top_right: 'tl_top_right', left: 'tl_left', center: 'tl_center', right: 'tl_right',
  radius: 'ts_radius', fill: 'ts_fill', focus_fill: 'tl_focus_fill', color: 'ts_bg_color', width: 'ts_w', size: 'ts_size',
  weight: 'tl_weight', uppercase: 'tl_uppercase', icon: 'tl_icon', position: 'tl_position', avatar: 'tl_avatar',
  variant: 'tl_style', zones: 'tl_items', ink: 'tl_ink', ink_width: 'tl_ink_width', offset: 'tl_offset',
  texture: 'tl_texture', caption: 'tl_caption', caption_fill: 'tl_caption_fill', caption_ink: 'tl_caption_ink',
  sticker: 'tl_sticker', tilt: 'tl_tilt', frame: 'tl_frame', window: 'tl_window', frame_on_top: 'tl_frame_top',
  lift: 'tl_lift', aspect: 'tl_aspect',
  text: 'te_text', focus_text: 'tl_focus_text', detail: 'tl_detail_ink', value: 'tl_value_ink', border_w: 'tl_border_w',
  font: 'tl_font', ui: 'tl_font_ui', title: 'tl_font_title', off: 'tl_off_color', knob: 'tl_knob',
  side: 'tl_side', panel: 'tl_panel', sheet: 'tl_sheet', glyph: 'tl_glyph', image: 'tl_image', bottom_left: 'tl_bottom_left', bottom_center: 'tl_bottom_center', bottom_right: 'tl_bottom_right',
  gradient: 'tl_gradient', solid: 'tl_solid', bottom: 'tl_bottom', top: 'tl_top', key: 'tl_key', key_focus: 'tl_key_focus',
  knob_off: 'tl_knob_off', track: 'tl_track', knob_shape: 'tl_knob_shape', bar: 'tl_knob_bar', thickness: 'tl_thickness',
  user: 'tl_i_user', clock: 'ts_clock', controllers: 'tl_i_controllers', audio: 'tl_i_audio', wifi: 'tl_i_wifi',
  battery: 'ts_battery', battery_percent: 'tl_i_battery_percent', confirm: 'tl_i_confirm', details: 'tl_i_details',
  back: 'tl_i_back', find: 'tl_i_find', settings: 'tl_i_settings', menu: 'tl_i_menu',
  recent: 'tl_r_recent', systems: 'tl_r_systems', collections: 'tl_r_collections', apps: 'tl_r_apps',
  tiny: 'tl_c_tiny', small: 'tl_c_small', medium: 'tl_c_medium', large: 'tl_c_large', huge: 'tl_c_huge',
  navigation: 'tl_s_navigation', select: 'tl_s_select', error: 'tl_s_error', launch: 'tl_s_launch',
  'quick-settings': 'tl_s_quick', screenshot: 'tl_s_screenshot',
  height: 'ts_h', knob_size: 'tl_knob_size', knob_off_size: 'tl_knob_off_size', checkbox: 'tl_checkbox', radio: 'tl_radio',
  check: 'tl_check', dot: 'tl_dot', shadow: 'tl_shadow', knob_border: 'tl_knob_border', knob_border_w: 'tl_knob_border_w',
  separator: 'tl_separator', decoration: 'tl_decoration', underline: 'tl_underline', decoration_color: 'tl_decoration_color',
  letter_spacing: 'tl_letter_spacing', show: 'ts_hint_show', both: 'ts_hint_both', label: 'ts_hint_label',
};
const tlWord = (w) => T(TL_WORDS[w] || w);
const tlPartName = (p) => (p.startsWith('el:') ? T('tl_p_el') : T('tl_p_' + p));

/* The remote: the console's buttons (inputd actions). */
const TL_REMOTE = [
  ['page_prev', 'L1'], ['menu_up', '▲'], ['page_next', 'R1'],
  ['menu_left', '◀'], ['menu_confirm', 'A'], ['menu_right', '▶'],
  ['menu_back', 'B'], ['menu_down', '▼'], ['face_north', 'X'],
];

/* ------------------------------------------------------- live view */

/* One screenshot + map at a time; a change during one asks for another. */
async function tlRefresh(delay = 0) {
  clearTimeout(TL.timer);
  if (delay) { TL.timer = setTimeout(() => tlRefresh(0), delay); return; }
  if (TL.busy) { TL.queued = true; return; }
  TL.busy = true;
  tlPaintStatus();
  try {
    const r = await act('studio.view', {}, { quiet: true });
    TL.map = r.map && Array.isArray(r.map.parts) ? r.map : null;
    TL.stamp = r.stamp || Date.now();
    TL.offline = false;
  } catch (e) {
    TL.offline = true;
  }
  TL.busy = false;
  if (TL.queued) { TL.queued = false; tlRefresh(150); }
  tlPaint();
}

/* Called by teSchedule (pages.js) once the console has the new theme. */
function tsAfterSave() {
  if (TS.root && TS.root.isConnected && TL.mode === 'live') tlRefresh(350);
}

async function tlKey(key) {
  try { await act('studio.key', { key }, { quiet: true }); } catch (e) { /* the view says it */ }
  tlRefresh(key === 'menu_confirm' || key === 'menu_back' || key === 'quick_menu' ? 650 : 300);
}

/* The screen's logical size and the theme shape (class) it falls in. */
function tlScreen() {
  const m = TL.map;
  if (!m) return null;
  const lw = m.w / (m.scale || 1), lh = m.h / (m.scale || 1);
  const ratio = lw / lh;
  const cls = Object.keys(TS_CLASSES).reduce((best, c) => {
    const [w, hh] = TS_CLASSES[c];
    return Math.abs(w / hh - ratio) < Math.abs(TS_CLASSES[best][0] / TS_CLASSES[best][1] - ratio) ? c : best;
  }, TS_BASE);
  const [cw, ch] = TS_CLASSES[cls];
  return { lw, lh, cls, sx: lw / cw, sy: lh / ch };
}

/* The page of theme.json an element id belongs to. */
function tlElPage(o, id) {
  /* Ids repeat across pages (each page's list is "content"): the page
   * on the console first. */
  const on = tlPage();
  if (on && tsScreen(o, on).els.some((e) => e.id === id)) return on;
  for (const p of TS_PAGES) {
    if (tsScreen(o, p.id).els.some((e) => e.id === id)) return p.id;
  }
  return TS.page;
}

function tlParts() {
  return TL.map ? TL.map.parts : [];
}

/* The smallest part under a point: rows win over their page, a chevron
 * over its row. */
function tlHit(x, y) {
  let best = null, el = null;
  /* Only the elements that draw nuubOS's parts themselves (bar items,
   * hints): a shape behind the game cards leaves the cards clickable. */
  const drawers = new Set(tsScreen(tsDoc(), tlPage() || 'home').els
    .filter((e) => e.kind === 'hint' || TS_BAR_KINDS.includes(e.kind)).map((e) => 'el:' + e.id));
  for (const [i, p] of tlParts().entries()) {
    if (x < p.x || y < p.y || x > p.x + p.w || y > p.y + p.h) continue;
    if (!best || p.w * p.h < best.p.w * best.p.h) best = { p, i };
    /* Such an element wins over the parts it draws itself
     * (a bar item is also "top_bar", a hint "bottom_bar"): it is dragged;
     * the style of those parts stays in "On This Screen". */
    if (drawers.has(p.p) && (!el || p.w * p.h < el.p.w * el.p.h)) el = { p, i };
  }
  if (el && best && !best.p.p.startsWith('el:')) {
    const b = best.p, e = el.p;
    if (b.x >= e.x - 1 && b.y >= e.y - 1 && b.x + b.w <= e.x + e.w + 1 && b.y + b.h <= e.y + e.h + 1) return el;
  }
  return best;
}

function tlSelect(part, idx, paint = true) {
  TL.part = part;
  TL.idx = idx;
  if (part && part.startsWith('el:')) {
    const o = tsDoc();
    const id = part.slice(3);
    TS.page = tlElPage(o, id);
    TS.sel = id;
    const s = tlScreen();
    if (s) TS.cls = s.cls;
  } else {
    TS.sel = null;
  }
  if (paint) tsRepaint();
}

function tlStage(view) {
  const s = tlScreen();
  const avail = Math.max(260, view.clientWidth - 24);
  if (!TL.map || !s) {
    return h('div', { class: 'tl-empty' },
      TL.busy ? icon('circle-notch', 'busy') : icon('tv'),
      h('p', { text: TL.busy ? T('tl_loading') : T('tl_offline') }),
      button(T('tl_refresh'), () => tlRefresh(0), { icon: 'rotate', key: 'tl-retry' }));
  }
  const k = Math.min(avail / s.lw, (window.innerHeight * 0.66) / s.lh, 2);
  const W = s.lw * k, H = s.lh * k;
  const stage = h('div', { class: 'tl-stage', tabindex: '0', style: `width:${W}px;height:${H}px`, 'aria-label': T('tl_pick') });
  stage.append(h('img', { class: 'tl-shot', src: '/api/studio.png?t=' + TL.stamp, alt: '', draggable: 'false' }));
  const layer = h('div', { class: 'tl-layer' });
  const box = (p, cls) => h('i', { class: 'tl-box ' + cls, style: `left:${p.x * k}px;top:${p.y * k}px;width:${p.w * k}px;height:${p.h * k}px` });
  if (TL.part) {
    for (const [i, p] of tlParts().entries()) {
      if (p.p === TL.part) layer.append(box(p, i === TL.idx ? 'sel' : 'same'));
    }
  }
  const hover = h('i', { class: 'tl-box hover', hidden: true });
  const tag = h('b', { class: 'tl-tag', hidden: true });
  layer.append(hover, tag);
  stage.append(layer);
  const at = (ev) => {
    const r = stage.getBoundingClientRect();
    return [(ev.clientX - r.left) / k, (ev.clientY - r.top) / k];
  };
  stage.addEventListener('pointermove', (ev) => {
    if (TL.drag) { tlDragMove(ev, k); return; }
    const [x, y] = at(ev);
    const hit = tlHit(x, y);
    if (!hit) { hover.hidden = true; tag.hidden = true; return; }
    Object.assign(hover.style, { left: hit.p.x * k + 'px', top: hit.p.y * k + 'px', width: hit.p.w * k + 'px', height: hit.p.h * k + 'px' });
    hover.hidden = false;
    tag.textContent = tlPartName(hit.p.p);
    Object.assign(tag.style, { left: hit.p.x * k + 'px', top: Math.max(0, hit.p.y * k - 22) + 'px' });
    tag.hidden = false;
  });
  stage.addEventListener('pointerleave', () => { hover.hidden = true; tag.hidden = true; });
  stage.addEventListener('pointerdown', (ev) => {
    const [x, y] = at(ev);
    /* The selected element is dragged from anywhere inside it, even over
     * smaller parts (a list over its game cards). */
    const cur = TL.part && TL.part.startsWith('el:') ? tlParts()[TL.idx] : null;
    if (cur && cur.p === TL.part && x >= cur.x && y >= cur.y && x <= cur.x + cur.w && y <= cur.y + cur.h && !ev.altKey) {
      tlDragStart(ev, cur, x, y, k, null);
      return;
    }
    const hit = tlHit(x, y);
    /* A free element is dragged at once; anything else is selected. */
    if (hit && hit.p.p.startsWith('el:')) {
      /* Selected without a repaint: the drag goes on on this picture
       * (a repaint replaced the stage under the pointer, so the first
       * drag of an element measured against a detached one and jumped). */
      const fresh = TL.part !== hit.p.p;
      if (fresh) tlSelect(hit.p.p, hit.i, false);
      tlDragStart(ev, hit.p, x, y, k, null);
      if (TL.drag) TL.drag.repaint = fresh;
      return;
    }
    if (hit) tlSelect(hit.p.p, hit.i);
    else tlSelect('background', -1);
  });
  stage.addEventListener('pointerup', (ev) => tlDragEnd(ev, k));
  /* Handles of a selected free element. */
  const sel = TL.part && TL.part.startsWith('el:') ? tlParts()[TL.idx] : null;
  if (sel && sel.p === TL.part) {
    const pts = { nw: [0, 0], n: [0.5, 0], ne: [1, 0], e: [1, 0.5], se: [1, 1], s: [0.5, 1], sw: [0, 1], w: [0, 0.5] };
    for (const [name, [fx, fy]] of Object.entries(pts)) {
      const hd = h('i', { class: 'ts-h ' + name, style: `left:${(sel.x + fx * sel.w) * k}px;top:${(sel.y + fy * sel.h) * k}px` });
      hd.addEventListener('pointerdown', (ev) => { ev.stopPropagation(); const [x, y] = at(ev); tlDragStart(ev, sel, x, y, k, name); });
      layer.append(hd);
    }
  }
  stage.addEventListener('keydown', (ev) => {
    const mod = ev.ctrlKey || ev.metaKey;
    if (mod && ev.key.toLowerCase() === 'z') { ev.preventDefault(); tsUndo(ev.shiftKey); return; }
    if (mod && ev.key.toLowerCase() === 'y') { ev.preventDefault(); tsUndo(true); return; }
    if (ev.key === 'Escape') { tlSelect(null, -1); return; }
    if (sel && (ev.key === 'Delete' || ev.key === 'Backspace')) { ev.preventDefault(); tsDelete(); return; }
    const d = { ArrowLeft: [-1, 0], ArrowRight: [1, 0], ArrowUp: [0, -1], ArrowDown: [0, 1] }[ev.key];
    if (d && sel) {
      ev.preventDefault();
      const st = ev.shiftKey ? 10 : 1;
      tlCommit(sel, { x: sel.x + d[0] * st * s.sx, y: sel.y + d[1] * st * s.sy, w: sel.w, h: sel.h });
    }
  });
  return stage;
}

/* Dragging a free element on the picture: an outline follows the
 * pointer; on release the new rectangle goes into theme.json. */
function tlDragStart(ev, p, x, y, k, handle) {
  ev.preventDefault();
  const stage = ev.currentTarget.closest ? ev.currentTarget.closest('.tl-stage') : null;
  const ghost = h('i', { class: 'tl-box ghost', style: `left:${p.x * k}px;top:${p.y * k}px;width:${p.w * k}px;height:${p.h * k}px` });
  if (stage) stage.querySelector('.tl-layer').append(ghost);
  TL.drag = { p, x0: x, y0: y, r: { x: p.x, y: p.y, w: p.w, h: p.h }, handle, ghost, moved: false, stage };
  try { (stage || ev.target).setPointerCapture(ev.pointerId); } catch (e) { /* ok */ }
}

function tlDragMove(ev, k) {
  const d = TL.drag;
  if (!d.stage || !d.stage.isConnected) d.stage = TS.root.querySelector('.tl-stage');
  if (!d.stage) return;
  const r0 = d.stage.getBoundingClientRect();
  const dx = (ev.clientX - r0.left) / k - d.x0, dy = (ev.clientY - r0.top) / k - d.y0;
  if (Math.abs(dx) + Math.abs(dy) > 1) d.moved = true;
  const p = d.p, hd = d.handle || '';
  let { x, y, w, h: hh } = p;
  if (!hd) { x += dx; y += dy; }
  if (hd.includes('w')) { x += dx; w -= dx; }
  if (hd.includes('e')) w += dx;
  if (hd.includes('n')) { y += dy; hh -= dy; }
  if (hd.includes('s')) hh += dy;
  d.r = { x, y, w: Math.max(4, w), h: Math.max(4, hh) };
  Object.assign(d.ghost.style, { left: d.r.x * k + 'px', top: d.r.y * k + 'px', width: d.r.w * k + 'px', height: d.r.h * k + 'px' });
}

function tlDragEnd() {
  const d = TL.drag;
  if (!d) return;
  TL.drag = null;
  if (d.moved) tlCommit(d.p, d.r);
  else tlPaint();
  if (d.moved && d.repaint) tlPaint();
}

/* A rectangle in the console's logical pixels, back to the element's
 * units at the theme shape the console has (themestudio.js geometry). */
function tlCommit(p, r) {
  const s = tlScreen();
  if (!s) return;
  const id = p.p.slice(3);
  TS.cls = s.cls;
  TS.page = tlElPage(tsDoc(), id);
  TS.sel = id;
  /* The picture is updated at once; the next screenshot confirms it. */
  Object.assign(p, r);
  tsCommitRect(id, { x: r.x / s.sx, y: r.y / s.sy, w: r.w / s.sx, h: r.h / s.sy });
}

/* ------------------------------------------------------- inspector */

function tlComp(o, name) {
  const own = (o.components && o.components[name]) || {};
  const base = (TS.base && TS.base.components && TS.base.components[name]) || {};
  return { own, base, cur: { ...base, ...own } };
}

function tlSetComp(name, fn) {
  tsEdit((x) => {
    x.components = x.components || {};
    const c = { ...(x.components[name] || {}) };
    fn(c);
    for (const k of Object.keys(c)) if (c[k] === undefined || c[k] === null || c[k] === '') delete c[k];
    if (Object.keys(c).length) x.components[name] = c; else delete x.components[name];
  });
}

function tlSeg(label, options, cur, onSet, key) {
  return h('div', { class: 'ts-style' }, h('span', { text: label }),
    h('div', { class: 'ts-seg' + (options.length > 3 && options.some(([, t]) => String(t).length > 6) ? ' wrap' : '') }, ...options.map(([v, text]) => h('button', {
      type: 'button', class: cur === v ? 'on' : '', text, data: { key: key + v },
      on: { click: () => onSet(cur === v ? undefined : v) },
    }))));
}

function tlCornerField(label, cur, onSet) {
  const px = typeof cur === 'number' ? cur : null;
  const named = typeof cur === 'string' ? cur : '';
  return h('div', { class: 'tl-corner' },
    tlSeg(label, TL_CORNERS.map((c) => [c, tlWord(c)]), named, onSet, 'tl-cn-'),
    tsSlider(T('tl_exact'), px === null ? undefined : px, 0, 48, (v) => onSet(v), 12));
}

function tlZones(name, comp, colors) {
  const cur = comp.cur;
  const has = ['left', 'center', 'right'].some((z) => Array.isArray(cur[z]));
  const zones = has ? { left: list(cur.left), center: list(cur.center), right: list(cur.right) } : null;
  const nodes = [h('h3', { text: T('tl_items') })];
  if (!zones) {
    nodes.push(h('p', { class: 'ts-hint', text: T('tl_items_hint') }),
      button(T('tl_items_custom'), () => tlSetComp(name, (c) => Object.assign(c, JSON.parse(JSON.stringify(TL_BAR_START[name])))), { icon: 'sliders', key: 'tl-z-start' }));
    return nodes;
  }
  const where = (it) => ['left', 'center', 'right'].find((z) => zones[z].includes(it)) || '';
  const move = (it, z) => tlSetComp(name, (c) => {
    for (const k of ['left', 'center', 'right']) c[k] = list(zones[k]).filter((x) => x !== it);
    if (z) c[z].push(it);
  });
  const up = (it) => tlSetComp(name, (c) => {
    for (const k of ['left', 'center', 'right']) {
      const l = list(zones[k]);
      const i = l.indexOf(it);
      if (i > 0) [l[i - 1], l[i]] = [l[i], l[i - 1]];
      c[k] = l;
    }
  });
  for (const it of TL_BAR_ITEMS[name]) {
    const z = where(it);
    nodes.push(h('div', { class: 'tl-zone' },
      h('span', { text: tlWord(it) }),
      h('div', { class: 'ts-seg' }, ...[['', T('tl_off')], ['left', 'L'], ['center', 'C'], ['right', 'R']].map(([v, t]) => h('button', {
        type: 'button', class: z === v ? 'on' : '', text: t, title: v ? tlWord(v) : T('tl_off'), data: { key: 'tl-z-' + it + v },
        on: { click: () => move(it, v) } }))),
      h('button', { type: 'button', class: 'ts-mini', title: T('ts_forward'), disabled: !z || zones[z].indexOf(it) <= 0, on: { click: () => up(it) } }, '▲')));
  }
  nodes.push(button(T('tl_items_reset'), () => tlSetComp(name, (c) => { delete c.left; delete c.center; delete c.right; }), { key: 'tl-z-reset' }));
  return nodes;
}

function tlTokenChips(tokens, colors) {
  const setColor = (tok, v) => tsEdit((x) => { teMood(x).colors[tok] = v; });
  return h('div', { class: 'ts-palette' }, ...tokens.map((tok) => {
    const input = h('input', { type: 'color', value: (colors[tok] || '#808080').slice(0, 7), 'aria-label': tsTokenName(tok) });
    input.addEventListener('change', () => setColor(tok, input.value));
    return h('label', { class: 'ts-chip', title: tsTokenName(tok) + ' (' + tok + ')' }, h('i', { class: colors[tok] ? '' : 'unset', style: colors[tok] ? `background:${colors[tok]}` : '' }, input), h('span', { text: tsTokenName(tok) }));
  }));
}

function tlPartPanel(o, colors) {
  const part = TL.part;
  const nodes = [h('div', { class: 'tl-head' },
    h('h3', { text: tlPartName(part) }),
    h('button', { type: 'button', class: 'ts-icon', title: T('tl_close'), on: { click: () => tlSelect(null, -1) } }, icon('xmark')))];
  const same = tlParts().filter((p) => p.p === part).length;
  if (same > 1) nodes.push(h('p', { class: 'ts-hint', text: T('tl_all_same', same) }));
  if (part === 'background') {
    nodes.push(...tsBackgroundPanel(o, colors), ...tlSystemArt('background'));
    nodes.push(h('h3', { text: T('tl_colors_here') }), tlTokenChips(TL_TOKENS.background, colors));
    return nodes;
  }
  const schema = TL_SCHEMA[part];
  if (schema) {
    const comp = tlComp(o, part);
    /* The bar's look and zones only shape nuubOS's own bar: when every
     * page draws the theme's bars they would change nothing. */
    const barParts = ['top_bar', 'bottom_bar'];
    const native = TS_PAGES.some((pg) => !(o.screens && o.screens[pg.id] && o.screens[pg.id].bars === 'theme'));
    if (barParts.includes(part) && !native) nodes.push(h('p', { class: 'ts-hint', text: T('ts_bar_words_only') }));
    for (const [key, type, a, b, step, def] of schema) {
      if (barParts.includes(part) && !native && (key === 'variant' || key === 'zones')) continue;
      if (TL_HIDE[part] && TL_HIDE[part][key] && TL_HIDE[part][key](comp.cur, o)) continue;
      const from = nodes.length;
      const cur = comp.cur[key];
      const set = (v) => tlSetComp(part, (c) => { c[key] = v; });
      if (type === 'enum') nodes.push(tlSeg(tlWord(key), a.map((v) => [v, tlWord(v)]), cur, set, 'tl-' + part + key));
      else if (type === 'color') nodes.push(tsSwatch(tlWord(key), cur, colors, set));
      else if (type === 'corner') nodes.push(tlCornerField(tlWord(key), cur, set));
      else if (type === 'num') nodes.push(tsSlider(tlWord(key), cur === undefined || cur === '' ? undefined : Number(cur), a, b, set, def !== undefined ? def : Math.max(a, 0)));
      else if (type === 'image') nodes.push(tlImageField(part, key, cur, set));
      else if (type === 'window') nodes.push(...tlWindowField(cur, set));
      else if (type === 'aspect') {
        /* Width / height, shown in hundredths (the slider steps by one). */
        nodes.push(tsSlider(tlWord(key) + ' %', cur ? Math.round(Number(cur) * 100) : 100, 50, 180, (v) => set(v === 100 && !cur ? undefined : v / 100)));
        if (cur) nodes.push(button(T('tl_aspect_cover'), () => set(undefined), { key: 'tl-aspect-x' }));
      }
      else if (type === 'bool') nodes.push(tlSeg(tlWord(key), [[true, T('tl_on')], [false, T('tl_off')]], cur, set, 'tl-' + part + key));
      else if (type === 'zones') nodes.push(...tlZones(part, comp, colors));
      /* Past the first six options, those of detail go under Advanced. */
      if (schema.length > 6 && !TL_COMMON.has(key)) nodes.slice(from).forEach(tsAdv);
    }
    if (part === 'game_card') nodes.push(...tlSystemArt('logo'));
    if (Object.keys(comp.own).length) {
      nodes.push(button(T('tl_reset_part'), () => tsEdit((x) => { if (x.components) delete x.components[part]; }), { icon: 'rotate-left', key: 'tl-reset-' + part }));
    }
  }
  if (TL_TOKENS[part]) {
    nodes.push(h('h3', { text: T('tl_colors_here') }), tlTokenChips(TL_TOKENS[part], colors));
    nodes.push(h('p', { class: 'ts-hint', text: T('tl_colors_hint') }));
  }
  if (part === 'game_card') nodes.push(...tlPagesParams(o));
  /* nuubOS's bars: replaced piece by piece by the theme's elements. */
  if ((part === 'top_bar' || part === 'bottom_bar') && tlPage()) {
    nodes.push(h('h3', { text: T('tl_screen') }),
      button(T('tl_customize'), () => tsCustomize(tlPage()), { icon: 'layer-group', key: 'tl-custom-bar', cls: 'primary' }),
      h('p', { class: 'ts-hint', text: T('tl_customize_hint') }));
  }
  return nodes;
}

/* A picture of a part (PNG, its own transparency): uploaded into the
 * theme's img/ folder, or taken away. */
function tlImageField(part, key, cur, set) {
  const pick = () => {
    const input = h('input', { type: 'file', accept: '.png' });
    input.addEventListener('change', async () => {
      const f = input.files[0];
      if (!f) return;
      const name = tsFileName('img/' + part + '-' + key, 'png');
      try { await upload(THEMES_EDIT + '/' + TS.id, f, { name, replace: true, mkdirs: true }); } catch (e) { toast(T('upload_failed', f.name), reason(e.code), true); return; }
      set(name);
    });
    input.click();
  };
  return h('div', { class: 'tl-zone' }, h('span', { text: tlWord(key) }),
    button(cur ? T('tl_replace') : T('tl_upload'), pick, { icon: 'image', key: 'tl-img-' + part + key }),
    cur ? button(T('tl_none'), () => set(undefined), { key: 'tl-img-x-' + part + key }) : null);
}

/* A picture for the system on the console's screen (theming.md
 * "Per-system art"): its background (background.systems) or its logo
 * on the system cards (system_logo.images). Without a system on screen,
 * a hint says how to get one. */
function tlSystemArt(kind) {
  const o = tsDoc();
  /* The system: the one picked here, else the one on the console. */
  const sys = TS.sys || (TL.map && TL.map.system) || '';
  const comp = kind === 'background' ? 'background' : 'system_logo';
  const key = kind === 'background' ? 'systems' : 'images';
  const map = ((o.components || {})[comp] || {})[key] || {};
  const nodes = [h('h3', { text: T(kind === 'background' ? 'tl_sys_bg' : 'tl_sys_logo') })];
  const count = Object.keys(map).length;
  if (count) nodes.push(h('p', { class: 'ts-hint', text: T('tl_sys_count', count) }));
  if (!TS.systems) {
    TS.systems = [];
    get('library').then((l) => { TS.systems = rows(l.system).map((r) => [r[0], r[1]]); tsRepaint(); }).catch(() => {});
  }
  const pickSys = h('select', { class: 'input ts-sys', 'aria-label': T('tl_sys_pick'), data: { key: 'tl-sys-pick-' + kind } },
    h('option', { value: '', text: T('tl_sys_pick') }),
    ...TS.systems.map(([id, name]) => h('option', { value: id, text: (map[id] ? '● ' : '') + name, selected: id === sys ? true : null })));
  pickSys.addEventListener('change', () => { TS.sys = pickSys.value; tsRepaint(); });
  nodes.push(pickSys);
  if (!sys) {
    nodes.push(h('p', { class: 'ts-hint', text: T('tl_sys_hint2') }));
    return nodes;
  }
  const set = (v) => tsEdit((x) => {
    x.components = x.components || {};
    const c = x.components[comp] = x.components[comp] || {};
    c[key] = c[key] || {};
    if (v) c[key][sys] = v; else delete c[key][sys];
    if (!Object.keys(c[key]).length) delete c[key];
    if (comp === 'system_logo') { if (c.images && !c.variant) c.variant = 'image'; else if (!c.images && c.variant === 'image') delete c.variant; }
  });
  if (comp === 'system_logo') {
    const v = ((o.components || {}).system_logo || {}).variant;
    nodes.push(tlSeg(T('tl_sys_logo_kind'), [['glyph', tlWord('glyph')], ['text', tlWord('text')], ['image', tlWord('image')]], v,
      (nv) => tsEdit((x) => { x.components = x.components || {}; const c = x.components.system_logo = x.components.system_logo || {}; if (nv) c.variant = nv; else delete c.variant; }), 'tl-sys-logo-'));
  }
  const pick = () => {
    const input = h('input', { type: 'file', accept: '.png,.jpg,.jpeg' });
    input.addEventListener('change', async () => {
      const f = input.files[0];
      if (!f) return;
      const name = tsFileName((kind === 'background' ? 'img/bg-' : 'img/logo-') + sys, /\.jpe?g$/i.test(f.name) ? 'jpg' : 'png');
      try { await upload(THEMES_EDIT + '/' + TS.id, f, { name, replace: true, mkdirs: true }); } catch (e) { toast(T('upload_failed', f.name), reason(e.code), true); return; }
      set(name);
    });
    input.click();
  };
  const cur = map[sys];
  const sysName = (TS.systems.find(([id]) => id === sys) || [])[1] || (TL.map && TL.map.system === sys && TL.map.system_name) || sys;
  nodes.push(h('div', { class: 'tl-zone' }, h('span', { text: sysName }),
    button(cur ? T('tl_replace') : T('tl_upload'), pick, { icon: 'image', key: 'tl-sys-' + kind }),
    cur ? button(T('tl_none'), () => set(undefined), { key: 'tl-sys-x-' + kind }) : null));
  return nodes;
}

/* Where the art sits inside a card's frame: x, y, width, height in % of
 * the card (game_card.window). */
function tlWindowField(cur, set) {
  const w = Array.isArray(cur) && cur.length === 4 ? cur.map(Number) : [0, 0, 100, 100];
  const names = ['tl_win_x', 'tl_win_y', 'tl_win_w', 'tl_win_h'];
  return [h('h3', { text: T('tl_window') }), ...w.map((v, i) => tsSlider(T(names[i]), v, i < 2 ? 0 : 10, 100, (n) => {
    const next = w.slice();
    next[i] = n;
    if (next[0] + next[2] > 100) next[2] = 100 - next[0];
    if (next[1] + next[3] > 100) next[3] = 100 - next[1];
    if (next[2] < 10) { next[2] = 10; next[0] = 90; }
    if (next[3] < 10) { next[3] = 10; next[1] = 90; }
    set(next.join() === '0,0,100,100' ? undefined : next);
  })), h('p', { class: 'ts-hint', text: T('tl_window_hint') })];
}

/* A system's games and Game Details without a layout of their own. */
function tlPagesParams(o) {
  const gl = (o.screens && o.screens.game_list && o.screens.game_list.params) || {};
  const gd = (o.screens && o.screens.game_details && o.screens.game_details.params) || {};
  const setP = (page, k, v) => tsEdit((x) => {
    x.screens = x.screens || {};
    x.screens[page] = x.screens[page] || {};
    const p = { ...(x.screens[page].params || {}) };
    if (v === undefined) delete p[k]; else p[k] = v;
    if (Object.keys(p).length) x.screens[page].params = p; else delete x.screens[page].params;
    if (!Object.keys(x.screens[page]).length) delete x.screens[page];
  });
  return [
    h('h3', { text: T('ts_page_games') }),
    tlSeg(T('tl_columns'), [[2, '2'], [3, '3'], [4, '4'], [5, '5'], [6, '6']], gl.columns, (v) => setP('game_list', 'columns', v), 'tl-col'),
    tlSeg(T('tl_info'), [[true, T('tl_on')], [false, T('tl_off')]], gl.info, (v) => setP('game_list', 'info', v), 'tl-info'),
    h('h3', { text: C(522, 'Game Details') }),
    tlSeg(T('tl_cover'), [['left', tlWord('left')], ['right', tlWord('right')]], gd.cover, (v) => setP('game_details', 'cover', v), 'tl-cover'),
  ];
}

/* With nothing selected: the whole theme, everything it can set. */
function tlThemePanel(o, colors) {
  const nodes = [h('p', { class: 'ts-hint', text: T('tl_pick') })];
  nodes.push(h('h3', { text: T('tl_all_colors') }), tlTokenChips(TL_ALL_TOKENS, colors));
  /* Fonts. */
  const fonts = { ...((TS.base && TS.base.fonts) || {}), ...(o.fonts || {}) };
  /* The theme's UI and title fonts: the catalogue, the theme's own files
   * or an upload (tsFontPick); nuubOS's font when none. */
  const setFont = (key) => (v) => tsEdit((x) => { x.fonts = x.fonts || {}; if (v) x.fonts[key] = v; else delete x.fonts[key]; });
  nodes.push(h('h3', { text: T('tl_fonts') }),
    h('div', { data: { key: 'tl-font-ui' } }, tsFontPick(T('tl_font_ui'), (o.fonts && o.fonts.ui) || '', setFont('ui'), 'tl-font-ui-', { theme: false, none: true })),
    h('div', { data: { key: 'tl-font-title' } }, tsFontPick(T('tl_font_title'), (o.fonts && o.fonts.title) || '', setFont('title'), 'tl-font-title-', { theme: false, none: true })),
    tsSlider(T('tl_text_scale'), Math.round((Number(fonts.scale) || 1) * 100), 80, 130, (v) => tsEdit((x) => { x.fonts = x.fonts || {}; x.fonts.scale = v / 100; })));
  /* Corners and lines. */
  const shape = { corners: { ...(((TS.base && TS.base.shape) || {}).corners || {}), ...(((o.shape || {}).corners) || {}) },
    border: (o.shape && o.shape.border !== undefined) ? o.shape.border : ((TS.base && TS.base.shape && TS.base.shape.border) || 1) };
  nodes.push(h('h3', { text: T('tl_corners') }));
  for (const c of TL_CORNERS) {
    nodes.push(tsSlider(tlWord(c), Number(shape.corners[c]) || 0, 0, c === 'huge' ? 64 : 48, (v) => tsEdit((x) => {
      x.shape = x.shape || {};
      x.shape.corners = { ...shape.corners, ...((x.shape && x.shape.corners) || {}), [c]: v };
    })));
  }
  nodes.push(tsSlider(T('tl_lines'), Number(shape.border) || 0, 0, 6, (v) => tsEdit((x) => { x.shape = x.shape || {}; x.shape.border = v; })));
  /* Motion. */
  const motion = { ...((TS.base && TS.base.motion) || {}), ...(o.motion || {}) };
  nodes.push(h('h3', { text: T('tl_motion') }),
    tsSlider(T('tl_speed'), Math.round((Number(motion.speed) || 1) * 100), 50, 200, (v) => tsEdit((x) => { x.motion = x.motion || {}; x.motion.speed = v / 100; })));
  /* Home's sections. */
  const rows = (o.screens && o.screens.home && Array.isArray(o.screens.home.rows)) ? o.screens.home.rows : null;
  const cur = rows || TL_HOME_ROWS;
  const setRows = (l) => tsEdit((x) => {
    x.screens = x.screens || {};
    x.screens.home = x.screens.home || {};
    if (l) x.screens.home.rows = l; else delete x.screens.home.rows;
  });
  nodes.push(h('h3', { text: T('tl_home_rows') }));
  for (const r of TL_HOME_ROWS) {
    const on = cur.includes(r);
    const i = cur.indexOf(r);
    nodes.push(h('div', { class: 'tl-zone' }, h('span', { text: tlWord(r) }),
      h('div', { class: 'ts-seg' },
        h('button', { type: 'button', class: on ? 'on' : '', text: T('tl_on'), disabled: r === 'systems', data: { key: 'tl-row-on-' + r }, on: { click: () => setRows(on ? cur.filter((x) => x !== r) : [...cur, r]) } })),
      h('button', { type: 'button', class: 'ts-mini', title: T('ts_forward'), disabled: !on || i <= 0, on: { click: () => { const l = [...cur]; [l[i - 1], l[i]] = [l[i], l[i - 1]]; setRows(l); } } }, '▲')));
  }
  nodes.push(h('p', { class: 'ts-hint', text: T('tl_home_rows_hint') }));
  /* Sounds (16 bit WAV). */
  nodes.push(h('h3', { text: T('tl_sounds') }));
  for (const cue of TL_SOUNDS) {
    const has = o.sounds && o.sounds[cue];
    nodes.push(h('div', { class: 'tl-zone' }, h('span', { text: tlWord(cue) }),
      button(has ? T('tl_replace') : T('tl_upload'), () => {
        const input = h('input', { type: 'file', accept: '.wav' });
        input.addEventListener('change', async () => {
          const f = input.files[0];
          if (!f) return;
          const name = tsFileName('sfx/' + cue, 'wav');
          try { await upload(THEMES_EDIT + '/' + TS.id, f, { name, replace: true, mkdirs: true }); } catch (e) { toast(T('upload_failed', f.name), reason(e.code), true); return; }
          tsEdit((x) => { x.sounds = x.sounds || {}; x.sounds[cue] = name; });
        });
        input.click();
      }, { icon: 'music', key: 'tl-snd-' + cue }),
      has ? button(T('tl_none'), () => tsEdit((x) => { delete x.sounds[cue]; }), { key: 'tl-snd-x-' + cue }) : null));
  }
  nodes.push(h('p', { class: 'ts-hint', text: T('tl_sounds_hint') }));
  nodes.push(...tsBackgroundPanel(o, colors), ...tsStylesPanel(o));
  return nodes;
}

/* Free element: the schematic editor's panel plus the basics. */
function tlElementPanel(o, colors) {
  const base = tsElementPanel(o, colors);
  if (!base) return null;
  const els = tsScreen(o, TS.page).els;
  const e0 = els.find((x) => x.id === TS.sel);
  const set = (fn) => tsEdit((x) => { const t = tsOwnEls(x, TS.page).find((y) => y.id === TS.sel); if (t) fn(t, x); });
  /* The list is drawn by nuubOS's rows / grid / pages: no look of its own. */
  if (e0.kind === 'list') return base;
  const extra = [h('h3', { text: T('tl_look') })];
  /* Shown or hidden (the eye of the layers too): kept in the theme. */
  if (tsCanDelete(o, e0)) {
    extra.push(tlSeg(T('ts_visible'), [[true, T('tl_on')], [false, T('tl_off')]], !e0.hidden,
      (v) => v !== undefined && set((t) => { if (v) delete t.hidden; else t.hidden = true; }), 'tl-vis-'));
  }
  extra.push(tsAdv(tsSlider(T('tl_opacity'), Math.round((e0.opacity === undefined ? 1 : Number(e0.opacity)) * 100), 5, 100, (v) => set((t) => { if (v >= 100) delete t.opacity; else t.opacity = v / 100; }))));
  if (e0.kind === 'rect') extra.push(...tsRectStyle(e0, set, colors));
  if (['text', 'clock'].includes(e0.kind)) {
    extra.push(tlSeg(tlWord('weight'), [[400, T('tl_regular')], [700, T('tl_bold')], [900, T('tl_black')]], e0.weight, (v) => set((t) => { if (v) t.weight = v; else delete t.weight; }), 'tl-w'),
      tlSeg(T('tl_align'), [['left', tlWord('left')], ['center', tlWord('center')], ['right', tlWord('right')]], e0.align, (v) => set((t) => { if (v) t.align = v; else delete t.align; }), 'tl-al'));
  }
  if (['text', 'clock'].includes(e0.kind)) extra.push(...tsTextFont(e0, set, 'tl-tf-'), ...tsTextBox(e0, set, colors, 'tl-tb-', { wrap: e0.kind === 'text' }));
  if (['caption', 'description'].includes(e0.kind)) {
    extra.push(...tsTextFont(e0, set, 'tl-cf-'), ...tsTextBox(e0, set, colors, 'tl-cb-', { valign: false, wrap: false }).slice(0, 1));
  }
  /* Pictures: how they fill the box, corners, an outline. */
  if (e0.kind === 'image' || e0.kind === 'logo') {
    extra.push(tsFitSeg(e0, set, 'tl-im', 'contain'),
      tsSlider(T('ts_radius'), Number(e0.radius) || 0, 0, 60, (v) => set((t) => { if (v) t.radius = v; else delete t.radius; })));
  }
  if (e0.kind === 'cover') extra.push(tsFitSeg(e0, set, 'tl-cv', 'contain'));
  if (e0.kind === 'backdrop') extra.push(tsFitSeg(e0, set, 'tl-bd', 'cover'));
  if (e0.kind === 'cover') {
    extra.push(tsSwatch(T('tl_border'), e0.border, colors, (v) => set((t) => { if (!v) { delete t.border; delete t.border_w; return; } t.border = v; if (!t.border_w) t.border_w = 2; })),
      tsSlider(T('tl_border_w'), Number(e0.border_w) || 0, 0, 16, (v) => set((t) => { if (v) t.border_w = v; else { delete t.border_w; delete t.border; } })));
  }
  /* The words of a bar piece or a button hint: colour, size, weight,
   * font, capitals (the user: "cambiare il font ... delle scritte"). */
  /* What a bar piece shows: the battery its icon, the percentage or both
   * (battery_percent = the percentage of the same piece), the user the
   * picture, the name or both. */
  if (e0.kind === 'battery' || e0.kind === 'battery_percent') {
    const cur = e0.kind === 'battery_percent' ? 'label' : e0.show || 'icon';
    extra.push(tlSeg(T('ts_hint_show'), [['icon', T('ts_hint_icon')], ['label', T('ts_show_pct')], ['both', T('ts_show_both_pct')]], cur,
      (v) => v && set((t) => { t.kind = 'battery'; if (v === 'icon') delete t.show; else t.show = v; }), 'tl-bs-'));
  }
  if (e0.kind === 'user') {
    extra.push(tlSeg(T('ts_hint_show'), [['both', T('ts_show_both_user')], ['icon', T('ts_show_pic')], ['label', T('ts_show_name')]], e0.show || 'both',
      (v) => v && set((t) => { if (v === 'both') delete t.show; else t.show = v; }), 'tl-us-'));
  }
  /* A picture of the theme's own in place of nuubOS's icon. */
  if (['battery', 'wifi', 'controllers', 'audio', 'user'].includes(e0.kind) && !(e0.kind === 'battery' && e0.show === 'label')) {
    const pick = () => {
      const input = h('input', { type: 'file', accept: '.png,.jpg,.jpeg' });
      input.addEventListener('change', async () => {
        const f = input.files[0];
        if (!f) return;
        const name = tsFileName('img/' + e0.id + '-icon', /\.jpe?g$/i.test(f.name) ? 'jpg' : 'png');
        try { await upload(THEMES_EDIT + '/' + TS.id, f, { name, replace: true, mkdirs: true }); } catch (e) { toast(T('upload_failed', f.name), reason(e.code), true); return; }
        set((t) => { t.icon = name; });
      });
      input.click();
    };
    extra.push(h('h3', { text: T('tl_glyph') }),
      h('div', { class: 'ts-row' }, button(T('ts_icon_upload'), pick, { icon: 'upload', key: 'tl-icon-up', cls: e0.icon ? 'primary' : '' }),
        e0.icon ? button(T('ts_icon_reset'), () => set((t) => { delete t.icon; }), { icon: 'rotate-left', key: 'tl-icon-reset' }) : null),
      h('p', { class: 'ts-hint', text: T('ts_icon_hint') }));
  }
  if (['user', 'battery_percent', 'hint'].includes(e0.kind) || (e0.kind === 'battery' && e0.show && e0.show !== 'icon')) {
    extra.push(h('h3', { text: T('ts_words') }),
      tsSwatch(T('ts_bg_color'), e0.color, colors, (v) => set((t) => { if (v) t.color = v; else delete t.color; })),
      tsSlider(T('ts_size'), Number(e0.font_size) || (e0.kind === 'hint' ? 16 : 19), 10, 32, (v) => set((t) => { t.font_size = v; })),
      tlSeg(tlWord('weight'), [[400, T('tl_regular')], [700, T('tl_bold')], [900, T('tl_black')]], e0.weight, (v) => set((t) => { if (v) t.weight = v; else delete t.weight; }), 'tl-ww'),
      ...tsTextFont(e0, set, 'tl-wf-'));
  }
  /* The bar's icons: their colour (the bar's when unset). */
  if (['wifi', 'battery', 'controllers', 'audio'].includes(e0.kind)) {
    extra.push(tsSwatch(T('ts_bg_color'), e0.color, colors, (v) => set((t) => { if (v) t.color = v; else delete t.color; })));
  }
  if (e0.kind === 'hint') {
    extra.push(tlSeg(T('ts_hint_show'), [['both', T('ts_hint_both')], ['icon', T('ts_hint_icon')], ['label', T('ts_hint_label')]], e0.show || 'both',
      (v) => v && set((t) => { if (v === 'both') delete t.show; else t.show = v; }), 'tl-hs-'),
    h('p', { class: 'ts-hint', text: T('ts_hint_ctx_' + (e0.bind || 'confirm')) }));
  }
  if (e0.kind === 'text') {
    extra.push(h('div', { class: 'ts-style' }, h('span', { text: T('tl_bind') }),
      h('div', { class: 'ts-seg wrap' }, ...TS_TEXT_BINDS.map(([v, key]) => h('button', {
        type: 'button', class: (e0.bind || '') === v ? 'on' : '', text: T(key), data: { key: 'tl-bind-' + v },
        on: { click: () => set((x) => { if (v) x.bind = v; else delete x.bind; if (!v && !x.text) x.text = T('ts_text'); }) } })))));
    if (['game.year', 'game.genre', 'game.players'].includes(e0.bind)) extra.push(h('p', { class: 'ts-hint', text: T('ts_b_details_only') }));
  }
  const at = base.findIndex((n) => n && n.classList && n.classList.contains('ts-row'));
  if (at >= 0) base.splice(at, 0, ...extra); else base.push(...extra);
  return base;
}

/* ----------------------------------------------------------- shell */

let tlStatusNode = null;
function tlPaintStatus() {
  if (!tlStatusNode) return;
  tlStatusNode.replaceChildren(TL.busy ? icon('circle-notch', 'busy') : icon(TL.offline ? 'triangle-exclamation' : 'tv'),
    h('span', { text: TL.busy ? T('tl_loading') : TL.offline ? T('tl_offline') : T('tl_live_hint') }));
}

function tlRemote() {
  const pad = h('div', { class: 'tl-pad' }, ...TL_REMOTE.map(([k, label]) => h('button', {
    type: 'button', class: 'tl-key' + (k === 'menu_confirm' ? ' a' : k === 'menu_back' ? ' b' : ''), text: label,
    title: T('tl_k_' + k), data: { key: 'tl-k-' + k }, on: { click: () => tlKey(k) } })));
  return [h('h3', { text: T('tl_remote') }), pad,
    h('div', { class: 'ts-row tl-jumps' },
      button(T('tl_k_quick_menu'), () => tlKey('quick_menu'), { icon: 'ellipsis-vertical', key: 'tl-qm' }),
      button(T('tl_k_settings'), () => tlKey('settings'), { icon: 'sliders', key: 'tl-set' }),
      button(T('tl_k_face_west'), () => tlKey('face_west'), { icon: 'circle-info', key: 'tl-y' }),
      button(T('tl_refresh'), () => tlRefresh(0), { icon: 'rotate', key: 'tl-ref' })),
    h('p', { class: 'ts-hint', text: T('tl_remote_hint') })];
}

function tlPartsList() {
  const seen = [];
  for (const [i, p] of tlParts().entries()) if (!seen.some((s) => s.p === p.p)) seen.push({ p: p.p, i });
  if (!seen.find((s) => s.p === 'background')) seen.unshift({ p: 'background', i: -1 });
  /* Drawn by the Quick Menu's own process: not in nuubUI's map. */
  for (const p of ['quick_menu', 'toast', 'osd', 'keyboard']) if (!seen.find((s) => s.p === p)) seen.push({ p, i: -1 });
  return [h('h3', { text: T('tl_parts') }), h('div', { class: 'ts-layers' }, ...seen.map((s) => h('div', {
    class: 'ts-layer' + (TL.part === s.p ? ' on' : ''), data: { key: 'tl-pl-' + s.p },
    on: { click: () => tlSelect(s.p, s.i) } }, icon(s.p.startsWith('el:') ? 'layer-group' : 'palette'), h('span', { text: tlPartName(s.p) }))))];
}

function tlPaint() {
  const root = TS.root;
  if (!root || !root.isConnected || TL.mode !== 'live') return;
  const o = tsDoc();
  const colors = tsColors(o);
  const view = root.querySelector('.ts-view');
  const hadFocus = document.activeElement && document.activeElement.classList.contains('tl-stage');
  const stage = tlStage(view);
  view.replaceChildren(h('div', { class: 'ts-stagewrap' }, stage));
  if (hadFocus && stage.focus) stage.focus({ preventScroll: true });
  root.querySelector('.ts-minis').replaceChildren();
  root.querySelector('.ts-undo').disabled = !TS.undo.length;
  root.querySelector('.ts-redo').disabled = !TS.redo.length;
  const s = tlScreen();
  const left = [...tlRemote(), ...tlPartsList()];
  const page = tlPage();
  if (s && page) {
    left.push(...tsScreenPanel(o, page),
    h('h3', { text: T('tl_library') }),
    h('div', { class: 'ts-add' }, ...TS_KINDS.filter((x) => (!x.home || page === 'home') && (!x.page || x.page === page)).map((x) => h('button', {
      type: 'button', class: 'ts-addbtn', data: { key: 'tl-add-' + (x.key || x.kind) },
      on: { click: () => { TS.page = page; TS.cls = s.cls; tlAdd(x); } } }, icon(x.icon), h('span', { text: x.label() })))),
    h('p', { class: 'ts-hint', text: T('tl_library_hint2') }));
  }
  root.querySelector('.ts-left').replaceChildren(...left);
  let panel = null;
  if (TL.part && TL.part.startsWith('el:')) panel = tlElementPanel(o, colors);
  else if (TL.part) panel = tlPartPanel(o, colors);
  root.querySelector('.ts-right').replaceChildren(...tsFold(panel || tlThemePanel(o, colors)));
  tlPaintStatus();
}

/* The theme page the console shows (studio map), '' over Settings etc. */
function tlPage() {
  return (TL.map && TL.map.page) || '';
}

/* Adding from the library starts the free layout of the page if needed. */
function tlAdd(x) {
  const o = tsDoc();
  if (!tsScreen(o, TS.page).els.some(tsEssential)) tsStartFree();
  tsAdd(x);
  TL.part = 'el:' + TS.sel;
  TL.idx = -1;
  tlPaint();
}

/* "Try on the Console": the console's own screen, opened on the scene
 * being edited when a button reaches it; back to the canvas. */
function tlMode(mode) {
  TL.mode = mode;
  TS.root.classList.toggle('tl-live', mode === 'live');
  TL.part = null;
  if (mode === 'live') {
    tlPaint();
    const key = { settings: 'settings', quick_menu: 'quick_menu' }[TS.scene];
    if (key) tlKey(key); else tlRefresh(0);
  } else tsPaint();
}
