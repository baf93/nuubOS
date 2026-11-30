# title: Region on the console: current time zone and keyboard written back (no change for the user), network time sync
# level: rc
# layer: D
# timeout: 90
# covers: daemon:regionald:SET_KEYBOARD daemon:regionald:SYNC_NOW
st="$(remote 'nuubos-regionalctl status')"
tz="$(kv timezone <<<"$st")"; kb="$(kv keyboard_layout <<<"$st")"; before="$(kv last_sync <<<"$st")"
qa_log "time zone $tz, keyboard $kb, automatic time $(kv automatic_time <<<"$st")"
check "set-timezone $tz (same value)" bash -c "remote \"nuubos-regionalctl set-timezone '$tz'\" | grep -q '^OK'"
check "set-keyboard $kb (same value, loadkeys on the console)" bash -c "remote \"nuubos-regionalctl set-keyboard '$kb'\" | grep -q '^OK'"
if [ "$(kv automatic_time <<<"$st")" = 1 ] && [[ " $QA_HAVE " == *" wifi "* ]]; then
    check "network time sync" bash -c "remote 'nuubos-regionalctl sync' | grep -q '^OK'"
    after="$(remote 'nuubos-regionalctl status' | kv last_sync)"
    check "last_sync moved forward ($before -> $after)" test "${after:-0}" -ge "${before:-0}" -a "${after:-0}" != 0
fi
st2="$(remote 'nuubos-regionalctl status')"
check "time zone and keyboard unchanged" test "$(kv timezone <<<"$st2")" = "$tz" -a "$(kv keyboard_layout <<<"$st2")" = "$kb"
qa_done
