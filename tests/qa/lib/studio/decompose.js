'use strict';
setTimeout(() => {
  const out = document.getElementById('out');
  try {
    TS.base = { format: 2, id: 'nuubos' };
    TE.json = JSON.stringify({ format: 2, id: 'webh', name: 'WEB-H', author: 'QA', version: '1.0', min_nuubos: '1.1', extends: 'nuubos' });
    const c = JSON.parse(TE.json);
    for (const p of ['home', 'game_list', 'game_details', 'start_game']) tsOwnEls(c, p);
    tsSplitRows(c.screens.home.elements);
    out.textContent = JSON.stringify(c);
  } catch (e) { out.textContent = 'ERR ' + e.message; }
}, 1500);
