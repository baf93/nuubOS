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
    } catch (e) { out.push('BAD script ' + e.message); }
    if (!out.length) out.push('ok ' + n + ' fields change the canvas');
    const o = document.createElement('pre'); o.id = 'qa-out'; o.textContent = out.join('\n'); document.body.append(o);
  }, 2500);
}());
