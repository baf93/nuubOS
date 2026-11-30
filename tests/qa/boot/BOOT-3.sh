# title: A/B slot confirmed, no pending or failed update
# level: nightly
# layer: D
# timeout: 30
st="$(remote 'nuubos-update-apply status')"
cmd="$(remote 'cat /proc/cmdline')"
slot="$(kv slot <<<"$st")"
check "running slot ($slot) is the one the kernel was booted from" grep -q "nuubos.slot=$slot" <<<"$cmd"
check "result=ok (got $(kv result <<<"$st"))" test "$(kv result <<<"$st")" = ok
check "nothing pending" test "$(kv pending <<<"$st")" = 0
check "not trying a new slot" test -z "$(kv trying <<<"$st")"
qa_done
