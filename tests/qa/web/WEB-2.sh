# title: Web Administration: every page topic, live events, static files, headers
# level: nightly
# layer: D
# timeout: 120
# changes: web
# covers: web.topic:status web.topic:system web.topic:audio web.topic:users web.topic:localization web.topic:regional web.topic:library web.topic:jobs web.topic:emu web.topic:emu_settings web.topic:remote web.topic:update web.topic:display web.topic:wifi web.topic:bluetooth web.topic:controllers web.topic:lighting web.topic:rumble web.topic:storage web.topic:themes web.topic:sync web.topic:scraper web.topic:bios web.topic:media web.topic:recovery web.topic:timezones web.topic:keyboards web.topic:filters web.topic:systems web.topic:wifi_ip web.topic:theme_versions web.topic:theme_inbox web.topic:deadzones
check "Web Administration running" web_on
check "sign-in" web_login || qa_done
for f in / /app.js /pages.js /app.css /i18n.js /api/public /api/i18n; do
    code="$(web_curl "$f" -o /dev/null -w '%{http_code}')"
    check "GET $f -> 200 (got $code)" test "$code" = 200
done
csp="$(web_curl / -D - -o /dev/null | grep -i '^content-security-policy:')"
check "Content-Security-Policy header" test -n "$csp"
# Every read topic the pages use (not "password": it returns the secret).
for t in status system audio users localization regional library jobs emu emu_settings remote update display wifi bluetooth controllers lighting rumble storage themes sync scraper bios media recovery timezones keyboards filters systems theme_inbox 'theme_versions&id=nuubos'; do
    body="$(web_curl "/api/get?t=$t" -w '\n%{http_code}')"
    code="$(tail -n1 <<<"$body")"
    if [ "$code" = 200 ] && head -n -1 <<<"$body" | python3 -c 'import json,sys; json.load(sys.stdin)' 2>/dev/null; then
        qa_ok "topic $t"
    else
        qa_bad "topic $t -> $code $(head -c 200 <<<"$body" | tr '\n' ' ')"
    fi
done
# Topics with arguments, read through D-Bus services.
ssid="$(remote 'iw dev wlan0 link' | sed -n 's/^\s*SSID: //p')"
if [ -n "$ssid" ]; then
    code="$(web_curl "/api/get?t=wifi_ip&ssid=$(python3 -c 'import sys,urllib.parse;print(urllib.parse.quote(sys.argv[1]))' "$ssid")" -o /dev/null -w '%{http_code}')"
    check "topic wifi_ip (current network) -> 200 (got $code)" test "$code" = 200
fi
cid="$(web_curl '/api/get?t=controllers' | python3 -c 'import json,sys,re; d=json.load(sys.stdin); m=re.search(r"[0-9a-f]{4}:[0-9a-f]{4}[^\"]*|internal[^\"]*", json.dumps(d)); print(m.group(0) if m else "")' 2>/dev/null)"
code="$(web_curl "/api/get?t=deadzones&id=${cid:-internal}" -o /dev/null -w '%{http_code}')"
check "topic deadzones (${cid:-internal}) -> 200 (got $code)" test "$code" = 200
# The stream sends a line only when something changes (a charging battery
# did, a full one does not, 2026-12-24): the display brightness set to the
# value it has makes one, nothing on screen changes.
evf="$QA_RUN/web-2.events"
web_curl /api/events -N --max-time 5 > "$evf" 2>/dev/null &
evp=$!
sleep 1
br="$(web_curl '/api/get?t=display' | python3 -c 'import json,sys; d=json.load(sys.stdin); print(int(float(d.get("brightness") or 0)))' 2>/dev/null)"
[ "${br:-0}" -ge 1 ] 2>/dev/null && web_curl /api/do -o /dev/null -H 'Content-Type: application/json' -H 'X-NuubOS: 1' -H "Origin: https://$(qa_host)" \
    --data-binary "{\"op\":\"display.brightness\",\"v\":\"$br\"}"
wait "$evp" 2>/dev/null
check "live events stream sends data (brightness $br set again)" grep -q '^data:' "$evf"
qa_done
