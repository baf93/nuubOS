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
for id in $pages; do
    out="$QA_RUN/logs/web-h-$id"
    timeout 60 "$ch" --no-sandbox --headless --virtual-time-budget=4000 --enable-logging=stderr --v=0 \
        --user-data-dir="$QA_RUN/web-h-profile" --dump-dom "http://127.0.0.1:$port/#/$id" > "$out.html" 2> "$out.log"
    errs=$(grep -E 'CONSOLE.*"(Uncaught|Unhandled)' "$out.log")
    rail=$(grep -o 'data-route="' "$out.html" | grep -c .)
    if [ -n "$errs" ]; then qa_bad "#/$id: $(printf '%s' "$errs" | head -1 | sed 's/.*CONSOLE[^"]*//')"
    elif [ "$rail" -ne "$want" ]; then qa_bad "#/$id: rail has $rail of $want pages"
    else qa_ok "#/$id loads, rail $rail/$want"; fi
done
# The Theme Studio (themestudio.js) on a free-layout theme: canvas,
# elements, layers and the shape selector drawn, no script error.
out="$QA_RUN/logs/web-h-studio"
timeout 60 "$ch" --no-sandbox --headless --virtual-time-budget=5000 --enable-logging=stderr --v=0 \
    --user-data-dir="$QA_RUN/web-h-profile" --dump-dom "http://127.0.0.1:$port/#/themes/qa" > "$out.html" 2> "$out.log"
errs=$(grep -E 'CONSOLE.*"(Uncaught|Unhandled)' "$out.log")
els=$(grep -o 'class="ts-el ' "$out.html" | grep -c .)
if [ -n "$errs" ]; then qa_bad "#/themes/qa: $(printf '%s' "$errs" | head -1 | sed 's/.*CONSOLE[^"]*//')"
elif ! grep -q 'class="ts-stage"' "$out.html"; then qa_bad "#/themes/qa: no studio canvas"
elif [ "$els" -lt 3 ] || ! grep -q 'class="ts-layer' "$out.html" || ! grep -q 'ts-classes' "$out.html"; then qa_bad "#/themes/qa: canvas without elements ($els), layers or shapes"
else qa_ok "#/themes/qa: Theme Studio draws $els elements, layers and shapes"; fi
qa_done
