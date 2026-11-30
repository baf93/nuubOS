# title: RGB LEDs: frame and off through rgbd, then the user's lighting effect re-applied by lightingd
# level: rc
# layer: D
# needs: rgb
# timeout: 60
# changes: web
# covers: daemon:rgbd:STATUS daemon:rgbd:FRAME daemon:rgbd:OFF
qa_needs rgb
st="$(remote 'nuubos-rgbctl status')"
check "rgbd supported, LEDs known ($st)" grep -q 'supported=1' <<<"$st"
n="$(sed -n 's/.*leds=\([0-9]*\).*/\1/p' <<<"$st")"
check "color red (one frame for all $n LEDs)" bash -c "remote 'nuubos-rgbctl color 255 0 0' | grep -q '^OK'"
check "backend active" bash -c "remote 'nuubos-rgbctl status' | grep -q 'backend=active'"
check "off" bash -c "remote 'nuubos-rgbctl off' | grep -q '^OK'"
# An animated user effect (lightingd) may send the next frame at once.
check "backend off (or re-activated by the user's animated effect)" bash -c "remote 'nuubos-rgbctl status' | grep -qE 'backend=(off|active)'"
# The user's lighting comes back from lightingd: its current effect again.
if web_on && web_login; then
    eff="$(web_curl '/api/get?t=lighting' | python3 -c 'import json,sys; d=json.load(sys.stdin); print(d.get("effect") or d.get("Effect") or "")' 2>/dev/null)"
    qa_log "user's lighting effect: ${eff:-unknown}"
    if [ -n "$eff" ]; then
        code="$(web_curl /api/do -o /dev/null -w '%{http_code}' -H 'Content-Type: application/json' -H 'X-NuubOS: 1' -H "Origin: https://$(qa_host)" --data-binary "{\"op\":\"light.effect\",\"v\":\"$eff\"}")"
        check "user's effect '$eff' re-applied (lightingd)" test "$code" = 200
        for _ in $(seq 1 10); do remote 'nuubos-rgbctl status' | grep -q 'backend=active' && break; sleep 0.5; done
        [ "$eff" = off ] || check "LEDs back on" bash -c "remote 'nuubos-rgbctl status' | grep -q 'backend=active'"
    fi
fi
qa_done
