'use strict';
/* Theme Studio: nuubOS's own Home on the canvas (docs/dev/theming.md
 * "nuubOS's Home on the canvas"; audit 2026-12-28: a theme of colours only
 * was shown as three rows without titles, and the first change stored
 * that). The numbers are home.slint's (home-s, home-label-h, home-big-h,
 * HomeSectionTitle, HomeInfoPanel, HomeShowcaseView, HomeTileView): a
 * change there is a change here. */

const tsIsRows = (e) => TS.page === 'home' && e.kind === 'list' && (e.bind || 'rows') === 'rows';

/* The sections shown, in the theme's order (screens.home.rows). */
function tsRowNames() {
  const of = (d) => d && d.screens && d.screens.home && d.screens.home.rows;
  const own = [of(tsVDoc()), of(TS.base)].find((r) => Array.isArray(r) && r.length) || [];
  const known = own.filter((r) => TS_SECTIONS.some(([b]) => b === r));
  return known.length ? known : TS_SECTIONS.map(([b]) => b);
}
const tsRowNow = () => { const l = tsRowNames(); return TS.play && l.includes(TS.play.sec) ? TS.play.sec : l[0]; };
const tsRowItems = (sec) => { const G = TS.games || {}; return G.recent ? G[sec] || [] : TS_SAMPLE.map((title) => ({ title })); };

function tsRowTitle(o, colors, text, lit, w, hh, px) {
  const s = tlComp(o, 'section_title').cur, fill = tsColor(s.fill, colors);
  const ink = (fill && tsColor(s.color, colors)) || (lit || fill ? colors.text : colors['text-secondary']);
  return h('div', { class: 'ts-rowtitle', style: `width:${w}px;height:${hh}px;gap:${10 * px / 19}px` },
    lit && !fill ? h('i', { style: `flex:none;width:${4 * px / 19}px;height:${px * 1.05}px;border-radius:2px;background:${colors['accent-light'] || colors.accent}` }) : null,
    h('span', { text: fill && s.uppercase ? text.toUpperCase() : text,
      style: `font-size:${px}px;font-weight:600;color:${ink};` + (fill ? `background:${fill};padding:0 ${px * 0.45}px;line-height:1.55;` : '') }));
}

function tsRowChip(colors, s, text, dot, ic) {
  return h('span', { class: 'ts-rowchip', style: `height:${30 * s}px;font-size:${14 * s}px;gap:${7 * s}px;padding:0 ${11 * s}px;background:${colors.surface};color:${colors.text}` },
    dot ? h('i', { style: `width:${10 * s}px;height:${10 * s}px;border-radius:50%;background:${dot}` }) : icon(ic), h('b', { text }));
}

/* A system or a collection: its name over a wash of its colour, three of
 * its covers stacked on the right. */
function tsRowShow(it, colors, w, hh, s, lit) {
  const pad = 12 * s, ch = hh - 2 * pad, cw = ch * 0.76, front = w - pad - cw;
  const tint = it.color || colors['accent-light'] || colors.accent;
  const face = lit ? colors['focus-fill'] || colors.surface : colors.surface;
  const covers = ((it.scope && tsScopeGames(it.scope)) || []).filter((g) => g.cover).slice(0, 3);
  const box = h('div', { class: 'ts-rowface', style: `border-radius:${16 * s}px;background:linear-gradient(225deg, color-mix(in srgb, ${tint} 58%, transparent), color-mix(in srgb, ${tint} 14%, transparent) 55%, transparent), ${face}` });
  covers.map((g, i) => [g, i]).reverse().forEach(([g, i]) => {
    const z = 1 - i * 0.08;
    box.append(h('img', { src: img(g.cover, 240), alt: '', draggable: 'false', style: `left:${front - i * cw * 0.5}px;top:${pad + ch * 0.06 * i}px;width:${cw * z}px;height:${ch * z}px;opacity:${[1, 0.82, 0.6][i]}` }));
  });
  if (!covers.length && it.icon) box.append(h('img', { src: img(it.icon, 160), alt: '', draggable: 'false', style: `left:${w - pad - ch * 0.8}px;top:${hh * 0.24}px;width:${ch * 0.62}px;height:${ch * 0.62}px;opacity:.75` }));
  const tw = (covers.length ? front - cw * 0.5 : w * 0.62) - pad;
  /* The face fades in under the words, as on the console. */
  if (covers.length) box.append(h('i', { class: 'ts-rowfade', style: `background:linear-gradient(90deg, color-mix(in srgb, ${face} 95%, transparent), color-mix(in srgb, ${face} 65%, transparent) 50%, transparent)` }));
  box.append(h('div', { class: 'ts-rowname', style: `left:${pad}px;bottom:${pad * 0.6}px;width:${tw}px;color:${lit ? colors['accent-text'] || colors.text : colors.text}` },
    h('b', { text: it.title, style: `font-size:${(it.title.length > 22 ? 15 : 18) * s}px` }),
    it.count === undefined ? null : h('span', { text: gamesText(it.count), style: `font-size:${14 * s}px;opacity:.8` })));
  return box;
}

/* An application: its icon in a well, its name beside it. */
function tsRowTile(it, colors, hh, s, lit) {
  const well = Math.min(hh - 28 * s, 56 * s);
  return h('div', { class: 'ts-rowface ts-rowtile', style: `border-radius:${16 * s}px;gap:${14 * s}px;padding:0 ${14 * s}px;background:${lit ? colors['focus-fill'] || colors.surface : colors.surface}` },
    h('i', { style: `width:${well}px;height:${well}px;border-radius:${12 * s}px;background:${colors.background}88` }, it.icon ? h('img', { src: img(it.icon, 160), alt: '', draggable: 'false' }) : null),
    h('b', { text: it.title, style: `font-size:${18 * s}px;color:${lit ? colors['accent-text'] || colors.text : colors.text}` }));
}

/* r = the list's rectangle in screen px, k = stage px per screen px. */
function tsHomeRows(e, r, colors, k, o) {
  const H = TS_CLASSES[TS.cls][1], hs = Math.max(1, Math.min(1.4, H / 480)), s = hs * k;
  /* Without nuubOS's bars the rows reach the bottom bar's place. */
  const barY = H - 52, near = 16 + Math.max(0, H * 52 / 480 - 52);
  const area = Math.abs(r.y + r.h - barY) <= near ? barY - r.y : r.h;
  const label = (e.titles === false ? 14 : 40) * hs, info = e.info === false ? 0 : 84 * hs;
  const pad = 22 * hs, gap = 16 * hs, sect = 14 * hs;
  const big = Math.max(130, Math.min(area * 0.52, area - label - info - 24 * hs));
  const chipH = Math.max(64 * hs, Math.min(96 * hs, (area - info - 2 * label - sect - 14 * hs) / 2));
  const chipW = Math.max(200 * hs, Math.min(300 * hs, (r.w - 2 * pad) / 2.3));
  const showH = Math.max(110, Math.min(area * 0.42, 260 * hs)), showW = Math.min(showH * 1.75, (r.w - 2 * pad) * 0.86);
  const names = tsRowNames(), now = tsRowNow(), on = tsLit(e);
  const size = { recent: big + info, apps: chipH };
  let y = 0;
  const at = names.map((n) => { const v = y; y += label + (size[n] || showH) + sect; return v; });
  const scroll = Math.max(0, Math.min(at[names.indexOf(now)] - 20 * hs, y - sect + 14 * hs - area));
  const shape = Number(tlComp(o, 'game_card').cur.aspect);
  const f = tlComp(o, 'focus').cur, fw = (Number(f.width) || 3) * k;
  const ring = `outline:${fw}px solid ${tsColor(f.color, colors) || colors['accent-light'] || colors.accent};outline-offset:${f.variant === 'border' ? -fw : 3 * k}px;`;
  const box = h('div', { class: 'ts-content ts-homerows', style: `bottom:auto;height:${area * k}px` });
  names.forEach((sec, n) => {
    const top = at[n] - scroll;
    if (top >= area || top + label + (size[sec] || showH) <= 0) return;
    const lit = on && sec === now, items = tsRowItems(sec), idx = Math.min(TS.play ? TS.at[tsAtKey(e.id, sec)] || 0 : 0, Math.max(0, items.length - 1));
    const hh = sec === 'recent' ? big : sec === 'apps' ? chipH : showH;
    const widths = items.map((it) => (sec === 'recent' ? hh * (shape || Math.max(0.5, Math.min(1.8, it.aspect || 0.75))) : sec === 'apps' ? chipW : showW));
    const lefts = [];
    widths.reduce((x, w) => { lefts.push(x); return x + w + gap; }, 0);
    const total = lefts.length ? lefts[lefts.length - 1] + widths[widths.length - 1] : 0;
    const off = Math.max(0, Math.min(lefts[idx] || 0, total - (r.w - 2 * pad)));
    const row = h('div', { class: 'ts-homerow', data: { sec }, style: `top:${top * k}px;height:${(label + (size[sec] || showH)) * k}px` });
    if (e.titles !== false) row.append(h('div', { style: `position:absolute;left:${pad * k}px;top:0` }, tsRowTitle(o, colors, C(...{ recent: [0, 'Recently Played'], systems: [840, 'Systems'], collections: [537, 'Collections'], apps: [135, 'Applications'] }[sec]), lit, (r.w - 2 * pad) * k, (label - 8 * hs) * k, 19 * s)));
    items.forEach((it, i) => {
      const x = pad + lefts[i] - off;
      if (x > r.w || x + widths[i] < 0) return;
      const here = lit && i === idx, w = widths[i];
      const card = h('div', { class: 'ts-homecard', data: { at: i, sec }, style: `left:${x * k}px;top:${label * k}px;width:${w * k}px;height:${hh * k}px;` + (sec !== 'recent' ? `border-radius:${16 * s}px;${here ? ring : ''}${lit ? '' : 'opacity:.62;'}` : '') });
      card.append(sec === 'recent' ? tsGameCard(o, colors, w * k, hh * k, k, here, it.title, '', undefined, it)
        : sec === 'apps' ? tsRowTile(it, colors, hh * k, s, here) : tsRowShow(it, colors, w * k, hh * k, s, here));
      row.append(card);
    });
    if (!items.length) {
      row.append(h('div', { class: 'ts-homecard ts-rowempty', style: `left:${pad * k}px;top:${label * k}px;width:${(r.w - 2 * pad) * k}px;height:${hh * k}px;border-radius:${16 * s}px;font-size:${18 * s}px;color:${colors.text};border:1px solid ${colors.surface}`,
        text: C(...{ recent: [714, 'Recently Played'], systems: [722, 'Systems'], collections: [537, 'Collections'], apps: [725, 'Applications'] }[sec]) }));
    }
    const g = items[idx];
    if (sec === 'recent' && info && g) {
      row.append(h('div', { class: 'ts-rowinfo', style: `left:${pad * k}px;top:${(label + big + 12 * hs) * k}px;width:${(r.w - 2 * pad) * k}px;gap:${6 * s}px;opacity:${lit ? 1 : 0.6}` },
        h('b', { text: g.title, style: `font-size:${24 * s}px;height:${32 * s}px;color:${colors.text};${tsFam('title')}` }),
        h('div', { style: `gap:${8 * s}px` }, g.system ? tsRowChip(colors, s, g.system, tsSystemColor(g.sys) || colors.accent) : null,
          g.last ? tsRowChip(colors, s, agoText(g.last), '', 'clock') : null, Number(g.time) ? tsRowChip(colors, s, playtimeText(g.time), '', 'play') : null)));
    }
    box.append(row);
  });
  return box;
}
const tsSystemColor = (id) => { const x = ((TS.games || {}).systems || []).find((y) => y.sys === id); return x ? x.color : ''; };
