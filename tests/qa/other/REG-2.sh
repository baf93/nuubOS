# title: Manual date and time: automatic time off, current time set by hand, automatic time and network sync back on
# level: rc
# layer: D
# timeout: 90
# covers: daemon:regionald:SET_LOCAL_TIME
qa_needs wifi
st="$(remote 'nuubos-regionalctl status')"
[ "$(kv automatic_time <<<"$st")" = 1 ] || qa_skip "automatic time is off on this console (the user's choice): not touched"
qa_restore 'nuubos-regionalctl set-auto-time 1; nuubos-regionalctl sync'
qa_touched "automatic time off for a few seconds (manual time = the current time), then on and synced"
check "set-local-time refused while automatic" bash -c "remote \"nuubos-regionalctl set-local-time '2026-01-01 00:00'\" | grep -q '^ERR automatic'"
check "automatic time off" bash -c "remote 'nuubos-regionalctl set-auto-time 0' | grep -q '^OK'"
now="$(remote "TZ=\$(cat /etc/timezone) date '+%Y-%m-%d %H:%M'")"
check "set-local-time '$now' (the current local time)" bash -c "remote \"nuubos-regionalctl set-local-time '$now'\" | grep -q '^OK'"
got="$(remote 'nuubos-regionalctl status' | sed -n 's/^local_date=//p;s/^local_time=//p' | tr '\n' ' ' | sed 's/ $//')"
check "clock shows it ($got)" test "$got" = "$now"
check "set-local-time bad format refused" bash -c "remote \"nuubos-regionalctl set-local-time 'yesterday'\" | grep -q '^ERR'"
check "automatic time on" bash -c "remote 'nuubos-regionalctl set-auto-time 1' | grep -q '^OK'"
check "network sync" bash -c "remote 'nuubos-regionalctl sync' | grep -q '^OK'"
dev="$(remote 'date +%s')"; host="$(date +%s)"; diff=$(( dev > host ? dev - host : host - dev ))
check "console clock within 60 s of the PC after the sync (diff ${diff}s)" test "$diff" -le 60
qa_done
