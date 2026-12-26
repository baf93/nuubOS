# title: Changing theme gives the memory back: Home's own after every built-in theme with a Home of its own, and at the end
# level: nightly
# layer: D
# needs: qa-profile
# timeout: 120
# docs/dev/perf-power.md "Pictures of a theme's Home". Every theme left its
# covers of every system behind: 129 MB after seven (2026-12-26).
qa_require_idle
id="$(qa_profile_id)"
was="$(remote "nuubos-themectl selected $id")"
qa_restore "nuubos-themectl select $id $(kv id <<<"$was") $(kv mood <<<"$was") >/dev/null"
own() { remote 'awk "/^(Anonymous|Swap):/{s+=\$2} END{print int(s/1024)}" /proc/$(pidof nuubui-home | cut -d" " -f1)/smaps_rollup'; }
remote "nuubos-themectl select $id nuubos" >/dev/null; sleep 6
start="$(own)"; worst=0; all=""
for t in terminal gazette lounge kapow cartridge jingle nuubos; do
    check "$t selected" test "$(remote "nuubos-themectl select $id $t")" = OK
    sleep 5; m="$(own)"; all="$all $t $m"; [ "$m" -gt "$worst" ] && worst="$m"
done
qa_log "MB:$all"
check "at most ${QA_THEME_MB:-45} MB with any theme ($worst)" test "$worst" -le "${QA_THEME_MB:-45}"
sleep 5; end="$(own)"
check "back to nuubOS: $end MB, $start before (at most 12 more: fonts, letters)" test "$end" -le $((start + 12))
qa_done
