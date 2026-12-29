# title: Product Audio on the console: every setting written back unchanged, volume key, short test sounds, lifecycle park/resume
# level: rc
# layer: D
# timeout: 120
# changes: web
# covers: daemon:audiod:STATUS daemon:audiod:ROUTE daemon:audiod:OUTPUT daemon:audiod:VOLUME daemon:audiod:DOWN daemon:audiod:SYSTEM daemon:audiod:MUSIC daemon:audiod:SFX daemon:audiod:TEST daemon:audiod:LIFECYCLE daemon:audiod:PARK daemon:audiod:RESUME daemon:audiod:APPLICATIONS
# Never run here: reset-defaults (it would erase the user's audio settings).
qa_require_idle
st0="$(remote 'nuubos-audioctl status')"
ok() { remote "$1" 2>&1 | grep -qE '^(OK|[a-z_.]+=|[0-9]+$|default|auto)' ; }
mode="$(kv mode <<<"$st0")"; sp="$(kv volume.speaker <<<"$st0")"; step="$(kv volume.step <<<"$st0")"
sys="$(kv volume.system <<<"$st0")"; hm="$(kv volume.home_music <<<"$st0")"; apps="$(kv volume.applications <<<"$st0")"
qa_log "mode $mode, speaker $sp, step $step, system $sys, home music $hm, applications $apps"
check "route answers" bash -c "remote 'nuubos-audioctl route' | grep -q ."
check "output $mode (same value)" bash -c "remote 'nuubos-audioctl output $mode' | grep -q '^OK'"
check "speaker volume $sp (same value)" bash -c "remote 'nuubos-audioctl volume speaker $sp' | grep -q '^OK'"
check "volume step $step (same value)" bash -c "remote 'nuubos-audioctl volume-step $step' | grep -q '^OK'"
check "system volume $sys (same value)" bash -c "remote 'nuubos-audioctl system-volume $sys' | grep -q '^OK'"
check "home music volume $hm (same value)" bash -c "remote 'nuubos-audioctl home-music-volume $hm' | grep -q '^OK'"
if [ "$sp" -gt 0 ] && [ "$sp" -lt 100 ]; then
    remote 'nuubos-audioctl volume-key down' >/dev/null
    down="$(remote 'nuubos-audioctl volume speaker')"
    remote 'nuubos-audioctl volume-key up' >/dev/null
    back="$(remote 'nuubos-audioctl volume speaker')"
    check "volume key down then up: $sp -> $down -> $back" test "$down" -lt "$sp" -a "$back" = "$sp"
fi
check "volume adjust 0 (answers the status, volume unchanged)" bash -c "remote 'nuubos-audioctl volume adjust 0' | grep -qx 'volume.speaker=$sp'"
check "interface sound (navigation)" bash -c "remote 'nuubos-audioctl sfx navigation' | grep -q '^OK'"
# At volume 0 the test sound does not start (nothing to hear).
if [ "$sp" -gt 0 ]; then
    check "test sound start" bash -c "remote 'nuubos-audioctl test-sound start' | grep -q '^OK'"
else
    qa_log "volume 0: test sound not started"
fi
sleep 1
check "test sound stop" bash -c "remote 'nuubos-audioctl test-sound stop' | grep -q '^OK'"
playing="$(kv home_music.playing <<<"$st0")"
if [ "$playing" = 0 ]; then
    check "home music start" bash -c "remote 'nuubos-audioctl music start' | grep -q '^OK'"
    check "home music stop" bash -c "remote 'nuubos-audioctl music stop' | grep -q '^OK'"
fi
check "lifecycle park" bash -c "remote 'nuubos-audioctl lifecycle park' | grep -q '^OK'"
check "lifecycle resume" bash -c "remote 'nuubos-audioctl lifecycle resume' | grep -q '^OK'"
# Applications volume is set only from the web panel: same value through it.
if web_on && web_login; then
    code="$(web_curl /api/do -o /dev/null -w '%{http_code}' -H 'Content-Type: application/json' -H 'X-NuubOS: 1' -H "Origin: https://$(qa_host)" --data-binary "{\"op\":\"audio.apps\",\"v\":\"$apps\"}")"
    check "applications volume $apps through the web panel (same value)" test "$code" = 200
fi
st1="$(remote 'nuubos-audioctl status')"
for k in mode volume.speaker volume.step volume.system volume.home_music volume.applications home_music.playing; do
    check "$k unchanged ($(kv "$k" <<<"$st0") -> $(kv "$k" <<<"$st1"))" test "$(kv "$k" <<<"$st0")" = "$(kv "$k" <<<"$st1")"
done
qa_done
