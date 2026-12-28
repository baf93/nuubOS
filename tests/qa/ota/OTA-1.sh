# title: Update check answers (SourceForge backend + GitHub fallback reachable)
# level: nightly
# layer: D
# timeout: 120
out="$(remote 'nuubos-updatectl check 2>&1')"
case "$out" in *"ERR busy"*) qa_skip "another update operation is running" ;; esac
check "updatectl check answers OK (got: $out)" grep -qE '^OK (available|current|none)' <<<"$out"
st="$(remote 'nuubos-updatectl status')"
qa_log "channel $(kv channel <<<"$st"), current $(kv current <<<"$st"), offered $(kv version <<<"$st")"
# The fallback must stay reachable even when the backend answers.
code="$(curl -s -o /dev/null -L --max-time 20 -w '%{http_code}' https://github.com/nuubos/nuubOS/releases)"
check "GitHub releases page reachable from the LAN (got $code)" test "$code" = 200
qa_done
