'use strict';
/* WEB-H: the Studio's tools (themetools.js) driven like a person would
 * (tools.html = index.html + this script, on #/themes/qa2, a fresh theme;
 * fake_web.py answers as a 720 x 720 console with a few games). */
(function () {
  const lines = [];
  const say = (ok, what) => lines.push((ok ? 'ok ' : 'BAD ') + what);
  const q = (sel) => document.querySelector(sel);
  const key = (k) => q(`[data-key="${k}"]`);
  const wait = (ms) => new Promise((r) => setTimeout(r, ms));
  const doc = () => JSON.parse(TE.json || '{}');
  const home = () => ((doc().screens || {}).home || {}).elements || [];
  const ctrl = (k) => document.body.dispatchEvent(new KeyboardEvent('keydown', { key: k, ctrlKey: true, bubbles: true, cancelable: true }));
  const ops = async () => (await (await fetch('/api/qa-ops')).json());
  const out = () => {
    const o = document.createElement('pre');
    o.id = 'qa-out';
    o.textContent = lines.join('\n');
    document.body.append(o);
  };
  const point = (el, type, x, y, more) => el.dispatchEvent(new PointerEvent(type, { pointerId: 1, clientX: x, clientY: y, bubbles: true, cancelable: true, ...more }));
  setTimeout(async () => {
    try {
      tsGuide(false);
      if (key('ts-guide-ok')) key('ts-guide-ok').click();
      say(TS.cls === '1:1' && key('ts-cls-1:1').classList.contains('mine'), 'opens in the console\'s own shape');
      say(!!q('.ts-stage img.ts-gart') && q('.ts-stage').textContent.includes('Fake Game 1'), 'the console\'s own games and covers');
      say(q('.ts-scene-now').textContent !== '' && !q('.ts-scenepick').open, 'one scene button');
      say(!/null|undefined/.test(q('.ts-view').textContent), 'no stray words on the canvas');
      q('.ts-scenepick summary').click();
      say(q('.ts-scenepick').open, 'the scenes in a menu');
      q('.ts-scenepick summary').click();
      const w0 = q('.ts-stage').getBoundingClientRect().width;
      key('ts-zoom-in').click();
      const w1 = q('.ts-stage').getBoundingClientRect().width;
      key('ts-zoom-1').click();
      say(w1 > w0 * 1.2 && Math.abs(q('.ts-stage').getBoundingClientRect().width - w0) < 1, 'zoom in and back');
      key('ts-wide').click();
      say(document.body.classList.contains('ts-wide') && getComputedStyle(q('#railwrap')).display === 'none', 'full screen');
      key('ts-wide').click();
      say(!document.body.classList.contains('ts-wide'), 'full screen off');

      /* Two texts of my own: moves are for every shape. */
      const text = TS_KINDS.find((k) => k.kind === 'text' && !k.bind);
      tsAdd(text); await wait(30);
      const a = TS.sel;
      tsCommitRect(a, { x: 100, y: 100, w: 90, h: 40 }); await wait(30);
      say(!((doc().overrides || {})['1:1'] || {})[a] && !!key('ts-scope-one'), 'a move counts for every shape');
      const at = JSON.stringify(home().find((e) => e.id === a).pos);
      key('ts-scope-one').click(); await wait(30);
      tsCommitRect(a, { x: 140, y: 120, w: 90, h: 40 }); await wait(30);
      say(!!((doc().overrides || {})['1:1'] || {})[a] && JSON.stringify(home().find((e) => e.id === a).pos) === at, 'or only for this one when asked');
      TS.scope = 'all';
      tsUndo(false); await wait(30);

      ctrl('d'); await wait(30);
      const b = TS.sel;
      say(b !== a && home().some((e) => e.id === b), 'Ctrl+D duplicates');
      tsCommitRect(b, { x: 300, y: 260, w: 90, h: 40 }); await wait(30);
      const node = (id) => q(`.ts-el[data-id="${id}"]`);
      point(node(a), 'pointerdown', 5, 5, { shiftKey: true }); await wait(30);
      say(tsSelIds().length === 2 && document.querySelectorAll('.ts-el.sel').length === 2, 'Shift+click selects two');
      say(!!key('ts-arr-top') && !key('ts-arr-hspace'), 'two selected: align');
      const n0 = TS.undo.length;
      key('ts-arr-top').click(); await wait(30);
      const rect = (id) => tsSelRects().find((x) => x[0] === id)[1];
      say(Math.abs(rect(a).y - rect(b).y) < 1 && TS.undo.length === n0 + 1, 'align top, one undo step');
      const [xa, xb] = [rect(a).x, rect(b).x];
      const bb = node(b).getBoundingClientRect();
      point(node(b), 'pointerdown', bb.left + 4, bb.top + 4);
      const st = q('.ts-stage');
      point(st, 'pointermove', bb.left + 44, bb.top + 34, { altKey: true });
      point(st, 'pointerup', bb.left + 44, bb.top + 34); await wait(30);
      say(tsSelIds().length === 2 && rect(a).x - xa > 5 && Math.abs((rect(a).x - xa) - (rect(b).x - xb)) < 2, 'dragging one moves both');
      const count = home().length;
      ctrl('c'); ctrl('v'); await wait(30);
      say(home().length === count + 2 && tsSelIds().length === 2, 'Ctrl+C, Ctrl+V: both again');
      key('ts-del').click(); await wait(30);
      say(home().length === count, 'delete removes both');
      tsSelect(a); tsPaint();
      key('ts-lk-' + a).click(); await wait(30);
      say(node(a).classList.contains('locked') && getComputedStyle(node(a)).pointerEvents === 'none', 'a locked element lets the pointer through');
      key('ts-lk-' + a).click();
      say(!tsLocked(a), 'unlocked');

      /* Unset colours say so; the names are words. */
      tsSelect(a); tsPaint();
      const auto = q('.ts-right .ts-tok.auto.on');
      say(!!auto, 'an unset colour is automatic');
      const adv = q('.ts-right details.ts-adv');
      say(!!adv && !adv.open, 'the rare options closed under Advanced');
      tsSelect(null); tsScene('style'); await wait(30);
      const chips = [...document.querySelectorAll('.ts-chip span')].map((x) => x.textContent);
      say(chips.length >= 20 && !chips.some((x) => /-|^[a-z]/.test(x)), 'colours by name: ' + chips.slice(0, 3).join(', '));
      tsScene('home'); await wait(30);

      /* On the canvas: the selection moved as on the console. */
      const view = () => q('.ts-view').textContent;
      const press = (k, t) => (t || document.body).dispatchEvent(new KeyboardEvent('keydown', { key: k, bubbles: true, cancelable: true }));
      tsSelect(null); tsPaint();
      key('ts-play').click(); await wait(30);
      say(document.querySelectorAll('.ts-view .ts-gface[style*="outline"]').length === 1, 'one selection on the whole screen');
      press('ArrowRight'); await wait(30);
      say(tsFocusItem().title === 'Fake Game 1', 'the right arrow: the next game');
      press('ArrowLeft'); press('ArrowLeft'); await wait(30);
      say(tsFocusItem().title === 'Fake Game 0', 'at the first card it stays');
      press('ArrowDown'); await wait(30);
      say(tsFocusItem().title === 'Fake Advance', 'down: the systems');
      press('ArrowDown'); press('ArrowDown'); await wait(30);
      say(tsFocusItem().title === 'Fake App' && view().includes('Fake Collection'), 'down again: the collections, the applications');
      press('ArrowUp'); press('ArrowUp'); await wait(30);
      say(tsFocusItem().title === 'Fake Advance', 'up: back to the systems');
      press('ArrowRight'); press('Enter'); await wait(300);
      say(TS.page === 'game_list' && view().includes('Only Super Game'), 'Enter: the games of that system');
      press('Enter'); await wait(60);
      say(TS.page === 'game_details' && view().includes('Only Super Game') && view().includes('1994'), 'Enter: its details');
      press('Escape'); press('Escape'); await wait(60);
      say(TS.page === 'home' && TS.play && tsFocusItem().title === 'Fake Super', 'Esc: back where it was');
      press('Escape'); await wait(30);
      say(!TS.play && location.hash.includes('/themes/qa2'), 'Esc again: editing, still in the Studio');

      /* Words written in place, by a second click. */
      const tap = (id) => { const n = node(id), r = n.getBoundingClientRect(); point(n, 'pointerdown', r.left + 3, r.top + 3); point(q('.ts-view .ts-stage'), 'pointerup', r.left + 3, r.top + 3); };
      tap(a); tap(a); await wait(30);
      say(!!key('ts-write'), 'double click: the words in place');
      key('ts-write').value = 'Written here';
      press('Enter', key('ts-write')); await wait(30);
      say(home().find((e) => e.id === a).text === 'Written here' && !key('ts-write'), 'Enter keeps them');
      await wait(500);

      /* The right button. */
      const nr = node(a).getBoundingClientRect(), c1 = home().length;
      node(a).dispatchEvent(new MouseEvent('contextmenu', { bubbles: true, cancelable: true, clientX: nr.left + 4, clientY: nr.top + 4 }));
      say(!!q('#ts-menu') && ['write', 'copy', 'dup', 'paste', 'up', 'lock', 'del'].every((k) => key('ts-m-' + k)), 'the right button\'s menu');
      key('ts-m-dup').click(); await wait(30);
      say(!q('#ts-menu') && home().length === c1 + 1, 'duplicate from the menu');
      tsUndo(false); await wait(30);

      /* Hard to read: said on the spot, and fixed. */
      const issues = () => [...document.querySelectorAll('.ts-issues .ts-issue')];
      tsEdit((x) => { const t = tsOwnEls(x, 'home').find((e) => e.id === a); t.color = '#101214'; t.pos = [20, 470]; t.size = [120, 8]; delete t.anchor; }); await wait(60);
      const ci = tsIssues().find((i) => i.kind === 'ti_contrast' && i.id === a);
      say(!!ci && !q('.ts-issues').hidden && issues().length > 0, 'dark words on dark: said');
      ci.fix(); await wait(60);
      say(!tsIssues().some((i) => i.id === a) && tsContrast(home().find((e) => e.id === a).color, tsColors(doc()).background) >= 4.5, 'fixed: readable');
      tsEdit((x) => { tsOwnEls(x, 'home').push({ id: 'warn-me', kind: 'text', text: 'Edge', font_size: 8, color: 'text', pos: [600, 10], size: [200, 40] }); }); await wait(1200);
      const two = tsIssues().filter((i) => i.id === 'warn-me');
      say(two.length === 2 && !issues().some((n) => /readability|offscreen/.test(n.textContent)), 'the compiler\'s lines in words, one each');
      two.find((i) => i.kind === 'ti_small').fix(); two.find((i) => i.kind === 'ti_off').fix(); await wait(60);
      const w = home().find((e) => e.id === 'warn-me');
      say(w.font_size === 11 && w.pos[0] === 440, 'small and past the edge: fixed');
      tsUndo(false); tsUndo(false); tsUndo(false); await wait(1000);

      /* Hold: the theme as it was. */
      const now = q('.ts-view').innerHTML, json = TE.json;
      press(' ', key('ts-before')); await wait(30);
      say(!!q('.ts-peek') && !view().includes('Written here') && TE.json === json, 'hold: the theme as it was, nothing changed');
      key('ts-before').dispatchEvent(new KeyboardEvent('keyup', { key: ' ', bubbles: true })); await wait(30);
      say(!q('.ts-peek') && q('.ts-view').innerHTML === now, 'let go: the present again');

      /* Add and Layers. */
      say(!q('.ts-left .ts-tab').hidden, 'the library first');
      key('ts-tab-layers').click(); await wait(30);
      say(q('.ts-left .ts-tab').hidden && key('ts-l-' + a).offsetParent !== null, 'the layers in their tab');
      say([...document.querySelectorAll('.ts-left .ts-layer > span')].every((n) => n.getBoundingClientRect().width > 90), 'every layer shows its name');
      say([...document.querySelectorAll('.ts-left .ts-layer.on .ts-mini')].every((n) => n.offsetParent !== null), 'the picked layer shows its buttons');
      key('ts-tab-add').click(); await wait(30);
      say(q('.ts-bar') === null, 'this page has its own bars');
      /* The bar pieces in the console's sizes: a square screen's scale is 1.33
       * for places, 1 for keys and words. */
      const stage = q('.ts-view .ts-stage'), px = stage.getBoundingClientRect().width / 640;
      const box = (sel) => { const n = stage.querySelector(sel); return n && n.getBoundingClientRect(); };
      const find = box('.ts-hint .ts-chip'), pad = box('.ts-controllers .icon'), clk = box('.ts-clock > span');
      say(TS.cls === '1:1' && find && Math.abs(find.width / px - 58) < 1.5 && stage.querySelector('.ts-hint .ts-face b') !== null, 'the keys in their shapes and sizes');
      say(pad && clk && pad.left > clk.right, 'the clock and the status icons apart on a square screen');
      const inside = q('.ts-right');
      say(inside.scrollWidth <= inside.clientWidth, 'nothing wider than the right column');
      tsScene('start_game'); tsEdit((x) => { tsOwnEls(x, 'start_game'); delete x.screens.start_game.bars; }); await wait(60);
      say(!!q('.ts-view .ts-bar') && q('.ts-view .ts-bar').textContent.includes('12:34'), 'nuubOS\'s own bars drawn with what they hold');
      tsUndo(false); tsScene('home'); await wait(30);

      /* Details, versions, export. */
      key('ts-info').click(); await wait(30);
      const f = q('form.dialog');
      f.querySelector('#f-author').value = 'Tester';
      f.querySelector('#f-version').value = '1.4';
      f.requestSubmit(); await wait(50);
      say(doc().author === 'Tester' && doc().version === '1.4', 'details: author and version stored');
      key('ts-versions').click(); await wait(100);
      say(document.querySelectorAll('.ts-vers .ts-ver').length === 2, 'the versions listed');
      key('ts-ver-name').value = 'Mine';
      key('ts-ver-save').click(); await wait(200);
      const l1 = await ops();
      const iv = l1.findIndex((x) => x.op === 'theme.version_save' && x.name === 'Mine');
      say(iv > 0 && l1.slice(0, iv).some((x) => x.op === 'theme.edit' && x.json.includes('Tester')), 'a version by name, after the last change');
      const was = TE.json;
      q('.ts-vers [data-key^="ts-ver-r-"]').click(); await wait(200);
      say((await ops()).some((x) => x.op === 'theme.version_restore') && TE.json !== was, 'restore takes the version');
      tsUndo(false); await wait(30);
      say(TE.json === was, 'undo brings the present back');
      key('te-export').click(); await wait(50);
      q('form.dialog').requestSubmit(); await wait(200);
      say((await ops()).some((x) => x.op === 'theme.export' && x.id === 'qa2'), 'export asks for the whole theme');
      say(tsNextVersion('1.4') === '1.5' && tsNextVersion('2') === '2.1', 'the next version proposed');

      /* The gallery: import (an older one asks), the dropped file, new. */
      location.hash = '#/themes'; await wait(400);
      say(!!key('te-import') && !!key('ti-in-dropped.nuubtheme'), 'import, and the file dropped into the folder');
      key('ti-in-dropped.nuubtheme').click(); await wait(200);
      say(!!q('form.dialog'), 'an older version asks first');
      q('form.dialog').requestSubmit(); await wait(200);
      say((await ops()).some((x) => x.op === 'theme.import' && x.force === '1'), 'then replaces');
      key('te-new').click(); await wait(300);
      say(document.querySelectorAll('.tw [data-key^="tw-base-"]').length >= 2 && !!q('.tw [data-key^="tw-mood-nuubos"]'), 'new theme: base, colours, font');
      say(!key('tw-base-mint') && !!q('.tw [data-key^="tw-mood-mint"]'), 'a theme that is only colours is offered as colours');
      key('tw-name').value = 'My New Theme';
      q('.tw [data-key^="tw-mood-nuubos"]').click();
      q('form.tw').requestSubmit();
      for (let i = 0; i < 60 && (q('form.tw') || !location.hash.includes('qa-copy')); i++) await wait(100);
      say((await ops()).some((x) => x.op === 'theme.duplicate' && x.name === 'My New Theme') && location.hash.includes('qa-copy') && !q('form.tw'), 'new theme: created and open');
    } catch (e) { say(false, 'script: ' + e.message + ' ' + String(e.stack).split('\n')[1]); }
    out();
  }, 2500);
}());
