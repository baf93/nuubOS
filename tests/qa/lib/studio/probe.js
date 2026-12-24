'use strict';
/* WEB-H: every Studio field (TL_SCHEMA) of every scene changes the
 * scene's canvas (the user 2026-12-24: "Alcune personalizzazioni non
 * fanno assolutamente nulla"). Fields its panel hides (TL_HIDE, the bar
 * look when every page draws its own bars) are skipped; ALLOW lists the
 * ones that only show elsewhere. Result lines in #qa-out: "ok ..." or
 * "BAD <scene> <part.key>". */
(function () {
  const out = [];
  /* Only shown on other screens than the scene's canvas. */
  const ALLOW = [
    /^(home|game_list|style)\t(top_bar|bottom_bar)\.variant=/,   // this page draws its own bars: the look is for nuubOS's bar on the others
    /^start_game\tfocus\.variant=/,                              // save cards: the chosen one always has an inner border
    /^quick_menu\tlist_row\.(detail|value)=/,                     // the Quick Menu's rows have no detail line or value
  ];
  /* A field that only shows with another one set. */
  const PAIR = { border: { border_w: 3 }, knob_border: { knob_border_w: 2 }, decoration_color: { decoration: 'line' }, caption_fill: { caption: true }, caption_ink: { caption: true }, frame_on_top: {}, radius: {}, ink_width: { ink: '#000000' }, offset: { ink: '#000000' }, tilt: { caption: true } };
  const wait = (ms) => new Promise((r) => setTimeout(r, ms));
  let n = 0;
  setTimeout(async () => {
    try {
      /* A title font of its own, so "title" draws apart from the UI font
       * (without one the console draws both in the UI font too). */
      tsEdit((x) => { x.fonts = { title: 'fonts/probe-title.ttf' }; }); await wait(40);
      for (const sc of TS_SCENES) {
        tsScene(sc.id); await wait(60);
        for (const p of (typeof tsScenePartsNow === 'function' ? tsScenePartsNow(sc) : sc.parts)) {
          const fields = TL_SCHEMA[p];
          if (!fields) continue;
          for (const f of fields) {
            const [k, type, a, b] = f;
            let v;
            if (type === 'color') v = '#ff00ff';
            else if (type === 'num') v = b;
            else if (type === 'corner') v = 23;
            else if (type === 'bool') v = true;
            else if (type === 'enum') v = a[a.length - 1];
            else continue;
            if (TL_HIDE[p] && TL_HIDE[p][k] && TL_HIDE[p][k](Object.assign({}, tlComp(tsVDoc(), p).cur, PAIR[k] || {}), tsVDoc())) continue;
            if ((p === 'top_bar' || p === 'bottom_bar') && (k === 'variant' || k === 'zones') && !TS_PAGES.some((pg) => { const x = tsVDoc(); return !(x.screens && x.screens[pg.id] && x.screens[pg.id].bars === 'theme'); })) continue;
            const before = document.querySelector('.ts-view').innerHTML;
            tsEdit((x) => { x.components = x.components || {}; x.components[p] = Object.assign({}, x.components[p] || {}, PAIR[k] || {}, { [k]: v }); });
            await wait(40);
            const after = document.querySelector('.ts-view').innerHTML;
            const line = `${sc.id}\t${p}.${k}=${v}`; n++;
            if (before === after && !ALLOW.some((re) => re.test(line))) out.push('BAD ' + line);
            tsUndo(false); await wait(30);
          }
        }
      }
      /* Every element option (round 4, the user: "vai elemento per
       * elemento"): added to its page, each option set, the canvas must
       * change. */
      const ELS = [
        ['home', 'text', { text: 'Probe words' }, [['valign', 'bottom'], ['wrap', true], ['letter_spacing', 4], ['text_shadow', '#ff00ff'], ['font', 'title'], ['font', 'fonts/Bangers-Regular.ttf'],
          ['uppercase', true], ['align', 'right'], ['weight', 900], ['color', '#ff00ff'], ['font_size', 30], ['opacity', 0.5], ['rot', 20], ['hidden', true]]],
        ['home', 'rect', {}, [['fill', '#ff00ff'], ['radius', 30], ['gradient', 'down', { fill2: '#00ff00' }], ['border', '#ff00ff', { border_w: 3 }], ['shadow', 12],
          ['shadow_color', '#ff00ff', { shadow: 8 }], ['shape', 'star'], ['shape', 'line'], ['shape', 'ellipse'], ['opacity', 0.5], ['hidden', true]]],
        ['home', 'rect', { shape: 'star' }, [['gradient', 'across', { fill2: '#00ff00' }], ['border', '#ff00ff', { border_w: 3 }], ['fill', '#ff00ff']]],
        ['game_details', 'cover', {}, [['fit', 'cover'], ['fit', 'stretch'], ['radius', 20], ['border', '#ff00ff', { border_w: 4 }]]],
        ['game_details', 'caption', {}, [['font', 'title'], ['uppercase', true], ['letter_spacing', 4], ['text_shadow', '#ff00ff'], ['align', 'center']]],
        ['game_details', 'chips', {}, [['fill', '#ff00ff'], ['color', '#ff00ff'], ['border', '#ff00ff', { border_w: 2 }], ['radius', 0], ['weight', 900], ['font', 'title'],
          ['uppercase', true], ['font_size', 24]]],
        ['game_details', 'description', {}, [['font', 'title'], ['uppercase', true], ['letter_spacing', 4], ['align', 'center'], ['color', '#ff00ff'], ['font_size', 24]]],
        ['home', 'clock', {}, [['font', 'title'], ['uppercase', true], ['letter_spacing', 4], ['text_shadow', '#ff00ff'], ['valign', 'bottom'], ['align', 'right'], ['weight', 900],
          ['color', '#ff00ff'], ['font_size', 40], ['opacity', 0.5], ['hidden', true]]],
        ['home', 'image', {}, [['radius', 20], ['opacity', 0.5], ['rot', 20], ['hidden', true]]],
        ['home', 'wifi', {}, [['color', '#ff00ff'], ['align', 'right'], ['opacity', 0.5]]],
        ['home', 'battery', {}, [['color', '#ff00ff'], ['align', 'right']]],
        ['home', 'controllers', {}, [['color', '#ff00ff'], ['align', 'right']]],
        ['home', 'audio', {}, [['color', '#ff00ff'], ['align', 'right']]],
        ['home', 'user', {}, [['color', '#ff00ff'], ['font_size', 28], ['weight', 900], ['uppercase', true], ['font', 'title'], ['align', 'right']]],
        ['home', 'battery_percent', {}, [['color', '#ff00ff'], ['font_size', 28], ['weight', 900], ['font', 'title'], ['align', 'right']]],
        ['home', 'battery', {}, [['show', 'both'], ['show', 'label'], ['color', '#ff00ff'], ['icon', 'img/probe.png'], ['align', 'right']]],
        ['home', 'wifi', {}, [['icon', 'img/probe.png'], ['color', '#ff00ff']]],
        ['home', 'user', { show: 'both' }, [['show', 'icon'], ['icon', 'img/probe.png']]],
        ['home', 'hint', { bind: 'confirm' }, [['bind', 'menu'], ['color', '#ff00ff'], ['font_size', 28], ['weight', 900], ['uppercase', true], ['font', 'title'],
          ['show', 'icon'], ['show', 'label'], ['align', 'right']]],
        ['game_details', 'backdrop', {}, [['fit', 'contain'], ['fit', 'stretch'], ['radius', 20], ['opacity', 0.8]]],
        ['game_details', 'actions', {}, [['direction', 'vertical'], ['labels', true], ['gap', 40], ['font_size', 30], ['align', 'right']]],
        /* A Home list: every look option (wrap / nav / scope only steer
         * the d-pad), then the pieces of a card template. */
        ['home', 'list', { bind: 'recent', layout: 'carousel', item: [100, 130] }, [['layout', 'grid'], ['layout', 'list'], ['layout', 'wheel'], ['layout', 'hero'], ['layout', 'shelf'],
          ['gap', 40], ['item', [160, 90]], ['focus_scale', 1.3], ['covers', false], ['ring', false], ['direction', 'vertical'], ['center', true]]],
        ['home', 'list', { bind: 'systems', layout: 'carousel', item: [120, 120], template: [
          { id: 'pr', kind: 'rect', pos: [0, 0], size: ['100%', '100%'], fill: 'surface' },
          { id: 'pt', kind: 'text', bind: 'item.title', pos: [0, '60%'], size: ['100%', '30%'], font_size: 14 },
          { id: 'pc', kind: 'cover', pos: [10, 10], size: [60, 60] }] }, [
          ['template.0.fill', '#ff00ff'], ['template.0.radius', 30], ['template.0.shape', 'star'], ['template.0.border', '#ff00ff', { 'template.0.border_w': 4 }],
          ['template.0.gradient', 'down', { 'template.0.fill2': '#00ff00' }], ['template.0.visible_when', 'focused'], ['template.0.hidden', true], ['template.0.opacity', 0.4],
          ['template.1.color', '#ff00ff'], ['template.1.font_size', 30], ['template.1.weight', 900], ['template.1.align', 'right'], ['template.1.valign', 'bottom'],
          ['template.1.uppercase', true], ['template.1.font', 'title'], ['template.1.letter_spacing', 4], ['template.1.text_shadow', '#ff00ff'], ['template.1.bind', 'item.detail'],
          ['template.2.radius', 20], ['template.2.border', '#ff00ff', { 'template.2.border_w': 4 }], ['template.2.fit', 'stretch']]],
      ];
      /* 'template.1.color' = a card piece's option. */
      const put = (el, obj) => { for (const [path, v] of Object.entries(obj)) {
        const ks = path.split('.'); let t = el;
        for (const x of ks.slice(0, -1)) t = t[x];
        t[ks[ks.length - 1]] = v;
      } };
      for (const [page, kind, init, props] of ELS) {
        tsScene(page); await wait(60);
        const k0 = TS_KINDS.find((y) => y.kind === kind && !y.key) || { kind };
        tsAdd(k0); await wait(40);
        const id = TS.sel;
        if (!id) { out.push('BAD could not add ' + kind + ' on ' + page); continue; }
        tsEdit((x) => { Object.assign(tsOwnEls(x, TS.page).find((y) => y.id === id), JSON.parse(JSON.stringify(init))); });
        await wait(30);
        for (const [k, v, pair] of props) {
          const before = document.querySelector('.ts-view').innerHTML;
          tsEdit((x) => { put(tsOwnEls(x, TS.page).find((y) => y.id === id), Object.assign({}, pair || {}, { [k]: v })); });
          await wait(30);
          const after = document.querySelector('.ts-view').innerHTML;
          n++;
          if (before === after) out.push(`BAD ${page}\t${kind}${init.shape ? '(' + init.shape + ')' : ''}.${k}=${v}`);
          tsUndo(false); await wait(20);
        }
      }
    } catch (e) { out.push('BAD script ' + e.message); }
    if (!out.length) out.push('ok ' + n + ' fields change the canvas');
    const o = document.createElement('pre'); o.id = 'qa-out'; o.textContent = out.join('\n'); document.body.append(o);
  }, 2500);
}());
