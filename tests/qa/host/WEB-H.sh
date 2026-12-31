# title: Web panel in a headless browser: every page loads without JS errors, the rail lists every page, the Theme Studio draws
# level: nightly
# layer: H
# timeout: 300
# Found 2026-12-04: RC6 shipped pages.js with a stray ')' (a SyntaxError drops the
# whole file: signed in, empty rail and page). The API tests could not see it.
# Browser: $QA_CHROME, else chromium/chrome in PATH, else Playwright's headless shell.
www="$REPO/package/nuubos/nuubos-remote/src/web/www"
ch="${QA_CHROME:-}"
[ -n "$ch" ] || ch="$(command -v chromium chromium-browser google-chrome 2>/dev/null | head -1)"
[ -n "$ch" ] || ch="$(find "$HOME/.cache/ms-playwright" -name chrome-headless-shell -type f 2>/dev/null | sort | tail -1)"
[ -x "$ch" ] || qa_skip "no headless Chromium (set QA_CHROME)"
port=$(( 20000 + RANDOM % 20000 ))
python3 -I "$QA_ROOT/lib/fake_web.py" "$www" "$port" & srv=$!
trap 'kill $srv 2>/dev/null' EXIT
sleep 1
pages=$(grep -oE "^page\('[a-z_-]+'" "$www/pages.js" | cut -d"'" -f2)
want=$(printf '%s\n' $pages | grep -c .)
[ "$want" -gt 0 ] || qa_bad "no page() found in pages.js"
# What a failure told by a service says (app.js FAILURES): the console's words, never the service's English.
t="$QA_RUN/web-h-failures.html"
{ echo '<!DOCTYPE html><meta charset="utf-8"><pre id="o"></pre><script>'
  echo 'let CAT = []; CAT[172] = "Password"; CAT[246] = "Operazione Bluetooth non riuscita: {0}"; CAT[253] = "扫描失败：{0}"; CAT[255] = "Échec de la connexion\u202f: {0}"; CAT[711] = "WPS no";'
  echo 'const fmt = (s, a) => s.replace(/\{(\d)\}/g, (m, i) => a[i]), C = (i, f, ...a) => fmt(CAT[i] || f, a);'
  sed -n '/^const failedText = /,/^};/p' "$www/app.js"
  echo 'const F = FAILURES; document.getElementById("o").textContent = "@" + [F.wifi("connect", "Authentication failed: wrong password"), F.wifi("connect", "Authentication failed"), F.wifi("scan", "Unable to start"), F.wifi("wps", "x"), F.bluetooth("pair", "org.x")].join("|") + "@";</script>'
} > "$t"
said="$(timeout 60 "$ch" --no-sandbox --headless --user-data-dir="$QA_RUN/web-h-profile-failures" --dump-dom "file://$t" 2>/dev/null | sed -n 's/.*<pre id="o">\(@.*@\)<.*/\1/p')"
want_said="$(printf '@Échec de la connexion\342\200\257: Password|Échec de la connexion|扫描失败|WPS no|Operazione Bluetooth non riuscita@')"
[ "$said" = "$want_said" ] && qa_ok "failures in the console's language" || qa_bad "failures: $said"
# The pages load side by side, four browsers at a time, each with a
# profile of its own; the checks read their files in order.
shoot() { # NAME ROUTE
    timeout 60 "$ch" --no-sandbox --headless --virtual-time-budget=5000 --enable-logging=stderr --v=0 \
        --user-data-dir="$QA_RUN/web-h-profile-$1" --dump-dom "http://127.0.0.1:$port/#/$2" > "$QA_RUN/logs/web-h-$1.html" 2> "$QA_RUN/logs/web-h-$1.log"
}
scenes="settings quick_menu toast osd keyboard login app_page style"
shots=0
shot() { shoot "$@" & shots=$(( shots + 1 )); pids="$pids $!"; if [ $(( shots % 4 )) -eq 0 ]; then wait $pids; pids=""; fi; }
pids=""
for id in $pages; do shot "$id" "$id"; done
for sc in $scenes; do shot "scene-$sc" "themes/qa/scene/$sc"; done
wait $pids
for id in $pages; do
    out="$QA_RUN/logs/web-h-$id"
    errs=$(grep -E 'CONSOLE.*"(Uncaught|Unhandled)|Content Security Policy' "$out.log")
    rail=$(grep -o 'data-route="' "$out.html" | grep -c .)
    if [ -n "$errs" ]; then qa_bad "#/$id: $(printf '%s' "$errs" | head -1 | sed 's/.*CONSOLE[^"]*//')"
    elif [ "$rail" -ne "$want" ]; then qa_bad "#/$id: rail has $rail of $want pages"
    else qa_ok "#/$id loads, rail $rail/$want"; fi
done
# A console without Wi-Fi and Bluetooth has no such sections, every other one has.
port2=$(( port + 2 ))
FAKE_NO_RADIO=1 python3 -I "$QA_ROOT/lib/fake_web.py" "$www" "$port2" & srv2=$!
trap 'kill $srv 2>/dev/null; kill $srv2 2>/dev/null' EXIT
sleep 1
all="$QA_RUN/logs/web-h-connectivity.html"
out="$QA_RUN/logs/web-h-noradio"
timeout 60 "$ch" --no-sandbox --headless --virtual-time-budget=4000 --enable-logging=stderr --v=0 \
    --user-data-dir="$QA_RUN/web-h-profile-noradio" --dump-dom "http://127.0.0.1:$port2/#/connectivity" > "$out.html" 2> "$out.log"
if grep -q 'data-key="\(wifi\|wifiwait\)"' "$all" && grep -q 'data-key="\(bt\|btwait\)"' "$all" \
    && grep -q 'data-key="ssh"' "$out.html" && ! grep -q 'data-key="\(wifi\|wifiwait\|bt\|btwait\)"' "$out.html"; then
    qa_ok "#/connectivity: Wi-Fi and Bluetooth only on a console that has them"
else qa_bad "#/connectivity: the sections do not follow what the console has"; fi
kill $srv2 2>/dev/null
# The theme editor's start: every theme as a card with its picture, edit
# and duplicate, and the card that starts from nothing.
out="$QA_RUN/logs/web-h-gallery"
timeout 60 "$ch" --no-sandbox --headless --virtual-time-budget=4000 --enable-logging=stderr --v=0 \
    --user-data-dir="$QA_RUN/web-h-profile" --dump-dom "http://127.0.0.1:$port/#/themes" > "$out.html" 2> "$out.log"
errs=$(grep -E 'CONSOLE.*"(Uncaught|Unhandled)|Content Security Policy' "$out.log")
cards=$(grep -o 'class="tg-card[ "]' "$out.html" | grep -c .)
if [ -n "$errs" ]; then qa_bad "#/themes: $(printf '%s' "$errs" | head -1 | sed 's/.*CONSOLE[^"]*//')"
elif [ "$cards" -lt 3 ] || ! grep -q 'data-key="tg-dup-qa"' "$out.html" || ! grep -q 'data-key="te-new"' "$out.html"; then qa_bad "#/themes: gallery cards ($cards), duplicate or new missing"
else qa_ok "#/themes: gallery of $cards cards with edit, duplicate and new"; fi
# The Theme Studio's live view (themelive.js): the console's picture, the
# parts of its map, the remote and the theme panel, no script error.
out="$QA_RUN/logs/web-h-live"
timeout 60 "$ch" --no-sandbox --headless --virtual-time-budget=5000 --enable-logging=stderr --v=0 \
    --user-data-dir="$QA_RUN/web-h-profile" --dump-dom "http://127.0.0.1:$port/#/themes/qa/live" > "$out.html" 2> "$out.log"
errs=$(grep -E 'CONSOLE.*"(Uncaught|Unhandled)|Content Security Policy' "$out.log")
parts=$(grep -o 'data-key="tl-pl-' "$out.html" | grep -c .)
if [ -n "$errs" ]; then qa_bad "#/themes/qa live: $(printf '%s' "$errs" | head -1 | sed 's/.*CONSOLE[^"]*//')"
elif ! grep -q 'class="tl-stage"' "$out.html" || ! grep -q 'class="tl-shot"' "$out.html"; then qa_bad "#/themes/qa live: no console picture"
elif [ "$parts" -lt 6 ] || ! grep -q 'class="tl-pad"' "$out.html" || ! grep -q 'tl-font-ui' "$out.html"; then qa_bad "#/themes/qa live: parts ($parts), remote or theme panel missing"
# Everything is an element: the page's Customize button and the whole
# library (bar items, hints, cover, game texts) on the page shown.
elif ! grep -q 'data-key="ts-custom-home"' "$out.html" || ! grep -q 'data-key="tl-add-hint"' "$out.html" || ! grep -q 'data-key="tl-add-game_name"' "$out.html" || ! grep -q 'data-key="tl-add-battery_percent"' "$out.html"; then qa_bad "#/themes/qa live: Customize or the element library missing"
else qa_ok "#/themes/qa live: console picture, $parts parts, remote, theme panel, customize, library"; fi
# The scenes' canvas (themestudio.js + themescenes.js), the default view:
# Home taken apart into elements, layers, the shape selector, every
# scene's button and the library (Home's sections in their modes, the
# custom elements), no script error.
out="$QA_RUN/logs/web-h-studio"
timeout 60 "$ch" --no-sandbox --headless --virtual-time-budget=5000 --enable-logging=stderr --v=0 \
    --user-data-dir="$QA_RUN/web-h-profile" --dump-dom "http://127.0.0.1:$port/#/themes/qa" > "$out.html" 2> "$out.log"
errs=$(grep -E 'CONSOLE.*"(Uncaught|Unhandled)|Content Security Policy' "$out.log")
els=$(grep -o 'class="ts-el ' "$out.html" | grep -c .)
if [ -n "$errs" ]; then qa_bad "#/themes/qa: $(printf '%s' "$errs" | head -1 | sed 's/.*CONSOLE[^"]*//')"
elif ! grep -q 'class="ts-stage"' "$out.html"; then qa_bad "#/themes/qa: no studio canvas"
elif [ "$els" -lt 3 ] || ! grep -q 'class="ts-layer' "$out.html" || ! grep -q 'ts-classes' "$out.html"; then qa_bad "#/themes/qa: canvas without elements ($els), layers or shapes"
elif ! grep -q 'data-key="ts-sc-settings"' "$out.html" || ! grep -q 'data-key="ts-sc-style"' "$out.html" || ! grep -q 'data-key="ts-pre-sec-systems"' "$out.html" || ! grep -q 'data-key="ts-pre-sec-systems-wheel"' "$out.html" || ! grep -q 'data-key="ts-pre-text"' "$out.html" || ! grep -q 'data-key="tl-mode-live"' "$out.html"; then qa_bad "#/themes/qa: scene buttons, library or Try on the Console missing"
else qa_ok "#/themes/qa: Theme Studio draws $els elements, layers, shapes, scenes and library"; fi
# A style scene drawn from the theme's components: Settings' parts.
for sc in $scenes; do
  out="$QA_RUN/logs/web-h-scene-$sc"
  errs=$(grep -E 'CONSOLE.*"(Uncaught|Unhandled)|Content Security Policy' "$out.log")
  mp=$(grep -o 'class="ts-mp' "$out.html" | grep -c .)
  if [ -n "$errs" ]; then qa_bad "#/themes/qa/scene/$sc: $(printf '%s' "$errs" | head -1 | sed 's/.*CONSOLE[^"]*//')"
  elif [ "$sc" = style ]; then
    if ! grep -q 'class="ts-overall"' "$out.html" || ! grep -q 'tl-font-ui' "$out.html"; then qa_bad "#/themes/qa/scene/style: shapes or theme panel missing"
    else qa_ok "#/themes/qa/scene/style: Home at every shape, colours and fonts"; fi
  elif [ "$mp" -lt 1 ] || ! grep -q 'data-key="ts-part-' "$out.html"; then qa_bad "#/themes/qa/scene/$sc: no parts drawn ($mp)"
  else qa_ok "#/themes/qa/scene/$sc: $mp parts drawn"; fi
done
# The scenes taken apart compile: the decomposition a first change stores
# (tests/qa/lib/studio) through the host theme compiler.
tb="$QA_ROOT/../../output/h700/host/bin/nuubos-theme-build"
if [ -x "$tb" ]; then
  dw="$QA_RUN/web-h-decompose"; rm -rf "$dw"; mkdir -p "$dw/www" "$dw/webh"
  cp -r "$www/." "$dw/www/"; cp "$QA_ROOT/lib/studio/decompose.html" "$QA_ROOT/lib/studio/decompose.js" "$QA_ROOT/lib/studio/interact.js" "$QA_ROOT/lib/studio/probe.js" "$QA_ROOT/lib/studio/tools.js" "$dw/www/"
  sed 's|</body>|<script src="interact.js"></script></body>|' "$www/index.html" > "$dw/www/interact.html"
  sed 's|</body>|<script src="probe.js"></script></body>|' "$www/index.html" > "$dw/www/probe.html"
  dport=$(( port + 1 ))
  sed 's|</body>|<script src="tools.js"></script></body>|' "$www/index.html" > "$dw/www/tools.html"
  python3 -I "$QA_ROOT/lib/fake_web.py" "$dw/www" "$dport" & dsrv=$!
  sleep 1
  timeout 60 "$ch" --no-sandbox --headless --virtual-time-budget=4000 --user-data-dir="$QA_RUN/web-h-profile" \
      --dump-dom "http://127.0.0.1:$dport/decompose.html" > "$dw/out.html" 2>/dev/null
  pids=""
  timeout 60 "$ch" --no-sandbox --headless --virtual-time-budget=12000 --window-size=1600,1000 --user-data-dir="$QA_RUN/web-h-profile-i" \
      --dump-dom "http://127.0.0.1:$dport/interact.html#/themes/qa2" > "$dw/interact.html" 2>/dev/null & pids="$pids $!"
  timeout 60 "$ch" --no-sandbox --headless --virtual-time-budget=20000 --window-size=1600,1000 --user-data-dir="$QA_RUN/web-h-profile-t" \
      --dump-dom "http://127.0.0.1:$dport/tools.html#/themes/qa2" > "$dw/tools.html" 2>/dev/null & pids="$pids $!"
  timeout 120 "$ch" --no-sandbox --headless --virtual-time-budget=60000 --window-size=1600,1000 --user-data-dir="$QA_RUN/web-h-profile-p" \
      --dump-dom "http://127.0.0.1:$dport/probe.html#/themes/qa2" > "$dw/probe.html" 2>/dev/null & pids="$pids $!"
  wait $pids
  kill "$dsrv" 2>/dev/null
  ilines=$(python3 -I -c 'import html,re,sys; m=re.search(r"<pre id=\"qa-out\">(.*?)</pre>", open(sys.argv[1]).read(), re.S); print(html.unescape(m.group(1)) if m else "BAD no result")' "$dw/interact.html")
  if [ -n "$ilines" ] && ! printf '%s\n' "$ilines" | grep -q '^BAD'; then qa_ok "Studio by hand: $(printf '%s\n' "$ilines" | grep -c '^ok') steps (guide, section in, stored, undo, card editor, Settings switch, Overall Style)"
  else qa_bad "Studio by hand: $(printf '%s\n' "$ilines" | grep '^BAD' | head -2 | tr '\n' ' ')"; fi
  # Theme Studio's tools (lib/studio/tools.js): the console's shape and
  # games, several at once, align, copy, lock, versions, details, export,
  # import, the new theme sheet.
  tlines=$(python3 -I -c 'import html,re,sys; m=re.search(r"<pre id=\"qa-out\">(.*?)</pre>", open(sys.argv[1]).read(), re.S); print(html.unescape(m.group(1)) if m else "BAD no result")' "$dw/tools.html")
  if [ -n "$tlines" ] && ! printf '%s\n' "$tlines" | grep -q '^BAD'; then qa_ok "Studio tools: $(printf '%s\n' "$tlines" | grep -c '^ok') steps"
  else qa_bad "Studio tools: $(printf '%s\n' "$tlines" | grep '^BAD' | head -4 | tr '\n' ' ')"; fi
  # Every field of every scene changes its canvas (lib/studio/probe.js).
  plines=$(python3 -I -c 'import html,re,sys; m=re.search(r"<pre id=\"qa-out\">(.*?)</pre>", open(sys.argv[1]).read(), re.S); print(html.unescape(m.group(1)) if m else "BAD no result")' "$dw/probe.html")
  if printf '%s\n' "$plines" | grep -q '^ok'; then qa_ok "Studio fields: $(printf '%s' "$plines" | sed 's/^ok //')"
  else qa_bad "Studio fields that change nothing: $(printf '%s\n' "$plines" | head -4 | tr '\n\t' '  ')"; fi
  if python3 -I - "$dw/out.html" "$dw/webh/theme.json" <<'PY'
import html, json, re, sys
m = re.search(r'<div id="out">(.*?)</div>', open(sys.argv[1]).read(), re.S)
s = html.unescape(m.group(1)) if m else ''
if not s.startswith('{'): print(s[:300]); sys.exit(1)
json.dump(json.loads(s), open(sys.argv[2], 'w'))
PY
  then
    res=$("$tb" --themes "$QA_ROOT/../../package/nuubos/nuubos-themes/src/themes" --check "$dw/webh" 2>&1)
    if printf '%s' "$res" | grep -q '^OK webh' && ! printf '%s' "$res" | grep -q 'WARN'; then qa_ok "Studio: every scene taken apart compiles clean"
    else qa_bad "Studio: scenes taken apart: $(printf '%s' "$res" | grep -v '^OK' | head -2 | tr '\n' ' ')"; fi
  else qa_bad "Studio: the scenes could not be taken apart"; fi
else qa_skip "Studio decomposition: no host theme compiler (build host-nuubos-themes)"; fi
qa_done
