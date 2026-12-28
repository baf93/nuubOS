'use strict';
/* WEB-H: the Theme Studio driven like a person would (interact.html =
 * index.html + this script, opened on #/themes/qa2, a fresh theme):
 * a ready-made section clicked in stores Home taken apart plus the new
 * list, undo brings the theme back, a click on a Settings part opens its
 * style and a choice there is stored. The lines go to #qa-out. */
(function () {
  const lines = [];
  const say = (ok, what) => lines.push((ok ? 'ok ' : 'BAD ') + what);
  const q = (sel) => document.querySelector(sel);
  const wait = (ms) => new Promise((r) => setTimeout(r, ms));
  const doc = () => JSON.parse(TE.json || '{}');
  const out = () => {
    const o = document.createElement('pre');
    o.id = 'qa-out';
    o.textContent = lines.join('\n');
    document.body.append(o);
  };
  setTimeout(async () => {
    try {
      say(!!q('.ts-stage') && !(doc().screens), 'canvas shown, theme untouched');
      say(!!q('.ts-guide [data-key="ts-guide-ok"]'), 'first visit: the three-step guide');
      q('[data-key="ts-guide-never"]').click();
      say(!q('.ts-guide') && localStorage.getItem('nuubos.studio.guide') === 'never', "guide: Don't Show Again remembered");
      q('[data-key="ts-guide"]').click();
      say(!!q('.ts-guide'), 'guide: the ? brings it back');
      q('[data-key="ts-guide-ok"]').click();
      say(!q('.ts-guide'), 'guide: Got It closes it');
      const tile = q('[data-key="ts-pre-sec-systems-wheel"]');
      say(!!tile, 'library: Systems as a wheel');
      tile.click();
      await wait(100);
      const els = ((doc().screens || {}).home || {}).elements || [];
      const ids = els.map((e) => e.id);
      say(['recent-1', 'systems-1', 'apps-1', 'clock-1'].every((i) => ids.includes(i)), 'Home stored taken apart: ' + ids.slice(0, 5).join(','));
      say(els.some((e) => e.id === 'systems-2' && e.layout === 'wheel'), 'the new wheel of systems');
      say(TS.sel === 'systems-2' && !!q('.ts-el.sel'), 'the new list selected on the canvas');
      tsUndo(false);
      await wait(50);
      say(!doc().screens, 'undo: the theme as it was');
      /* The card editor, full screen: a design, the pieces, arrows, Esc. */
      /* nuubOS's own Home: as on the console, kept by a change beside it. */
      const secs = () => [...document.querySelectorAll('.ts-view .ts-homerow')].map((n) => n.dataset.sec).join();
      say(secs().startsWith('recent,systems') && document.querySelectorAll('.ts-view .ts-rowtitle').length >= 2 && !!q('.ts-view .ts-rowinfo'), "nuubOS's Home drawn with its titles and the game's words: " + secs());
      tsEdit((x) => { tsOwnEls(x, 'home').find((e) => e.kind === 'clock').font_size = 24; });
      await wait(50);
      const kept = doc().screens.home.elements.filter((e) => e.kind === 'list');
      say(kept.length === 1 && kept[0].bind === 'rows' && !!q('.ts-view .ts-rowinfo'), "a change to the clock keeps nuubOS's rows");
      tsUndo(false);
      TS.sel = 'content';
      tsPaint();
      await wait(50);
      q('[data-key="ts-split"]').click();
      await wait(50);
      TS.sel = 'recent-1';
      tsPaint();
      await wait(50);
      const cdo = q('[data-key="ts-cd-open"]');
      say(!!cdo, 'card design: Open the Card Editor');
      cdo.click();
      await wait(50);
      say(!!document.getElementById('ts-cardfull'), 'card editor full screen');
      document.querySelector('#ts-cardfull [data-key="ts-design-row"]').click();
      await wait(100);
      const rl = () => (((doc().screens || {}).home || {}).elements || []).find((e) => e.id === 'recent-1') || {};
      say((rl().template || []).length === 3 && JSON.stringify(rl().item) === '[300,72]', 'card editor: the Row design stored');
      const cf = document.getElementById('ts-cardfull');
      say(!!cf && cf.querySelectorAll('.ts-cf-cards > *').length === 4 && cf.querySelectorAll('.ts-cf-left .ts-layer').length === 3, 'card editor: the cards as on the console, the pieces');
      cf.querySelector('.ts-cf-left .ts-layer').click();
      await wait(50);
      const pid = TS_CARD.sel;
      const px = () => String(((rl().template || []).find((x) => x.id === pid) || { pos: [''] }).pos[0]);
      const x0 = px();
      document.getElementById('ts-cardfull').dispatchEvent(new KeyboardEvent('keydown', { key: 'ArrowRight', bubbles: true }));
      await wait(100);
      say(!!pid && !!document.querySelector('#ts-cardfull .ts-cf-right h3') && px() !== x0, 'card editor: a piece chosen and moved with the arrows');
      document.getElementById('ts-cardfull').dispatchEvent(new KeyboardEvent('keydown', { key: 'Delete', bubbles: true }));
      await wait(100);
      say((rl().template || []).length === 2 && !!document.getElementById('ts-cardfull') && location.hash.includes('/themes/qa2'), 'card editor: Delete removes the piece, the page stays');
      document.getElementById('ts-cardfull').dispatchEvent(new KeyboardEvent('keydown', { key: 'Escape', bubbles: true }));
      await wait(50);
      say(!document.getElementById('ts-cardfull'), 'card editor: Esc closes it');
      for (let i = 0; i < 10 && doc().screens; i++) { tsUndo(false); await wait(30); }
      TS.sel = null;
      tsPaint();
      await wait(50);
      say(!!q('[data-key="ts-sc-settings"]') && location.hash.includes('/themes/qa2'), 'after the card editor: still in the Studio');
      q('[data-key="ts-sc-settings"]').click();
      await wait(50);
      const sw = q('.ts-mock [data-part="toggle"]');
      say(!!sw, 'Settings drawn with its switch');
      sw.click();
      await wait(50);
      const sq = q('[data-key="tl-togglevariantsquare"]');
      say(!!sq, 'the switch style panel');
      sq.click();
      await wait(50);
      say(((doc().components || {}).toggle || {}).variant === 'square', 'square switch stored');
      say(!!q('.ts-mock [data-part="toggle"].on'), 'the part stays chosen');
      q('[data-key="ts-sc-style"]').click();
      await wait(50);
      say(!!q('.ts-overall') && !!q('[data-key="tl-font-ui"]'), 'Overall Style: shapes, fonts');
      /* Sync off: a change waits on the page, Send hands it over. */
      await wait(900);
      const sent = [];
      const act0 = window.act;
      window.act = (n, a, o) => { if (n === 'theme.edit') sent.push(a); return act0(n, a, o); };
      q('[data-key="ts-sync"]').click();
      await wait(50);
      tsEdit((x) => { x.description = 'sync probe'; });
      await wait(900);
      const send = q('[data-key="ts-send"]');
      say(sent.length === 0 && !!send && !send.hidden && !q('.ts-sync').classList.contains('on'), 'sync off: the change waits, Send shown');
      send.click();
      await wait(100);
      say(sent.length === 1 && send.hidden, 'Send: the change goes to the console');
      q('[data-key="ts-sync"]').click();
      await wait(50);
      say(q('.ts-sync').classList.contains('on'), 'sync back on');
      window.act = act0;
    } catch (e) { say(false, 'script: ' + e.message); }
    out();
  }, 2500);
}());
