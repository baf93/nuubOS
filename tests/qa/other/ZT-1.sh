# title: ZeroTier on the console: zerotier-one starts, gets its node ID and goes online, bad network IDs refused, off again; no network joined
# level: nightly
# layer: D
# timeout: 180
# covers: service:S49nuubos-ztd
# GitHub #63. Joining a real network needs one the user controls (approve
# the node): by hand, docs/dev/connectivity.md "ZeroTier".
qa_needs wifi
st0="$(remote 'nuubos-ztctl status')"
check "ztd answers" test "$(kv end <<<"$st0")" = 1
on0="$(kv enabled <<<"$st0")"
[ "$on0" = 1 ] && qa_skip "ZeroTier is on (the user's): not touched"
qa_restore 'nuubos-ztctl disable >/dev/null; true'
qa_touched "ZeroTier turned on for the test (no network joined), off again after"
w() { for _ in $(seq 1 "$3"); do [ "$(remote 'nuubos-ztctl status' | kv "$1")" = "$2" ] && return 0; sleep 1; done; return 1; }
check "enable" bash -c "remote 'nuubos-ztctl enable' | grep -q '^OK'"
check "zerotier-one running" w running 1 10
# zerotier-one answers its API once its start is done (identity, port
# mapping with the router, ZeroTier's roots): ~2 s on the CubeXX.
t0=$(date +%s)
check "local API answers (ready)" w ready 1 120
qa_log "ZeroTier ready after $(( $(date +%s) - t0 )) s"
node="$(remote 'nuubos-ztctl status' | kv node)"
check "node ID ($node)" grep -Eq '^[0-9a-f]{10}$' <<<"$node"
check "online" w online 1 120
check "runs niced (10)" bash -c "[ \"\$(remote 'cut -d\" \" -f19 /proc/\$(pidof zerotier-one)/stat')\" = 10 ]"
check "bad network ID refused" bash -c "remote 'nuubos-ztctl join 123' | grep -q '^ERR network-id'"
check "no network joined" bash -c "! remote 'nuubos-ztctl status' | grep -q '^network='"
check "disable" bash -c "remote 'nuubos-ztctl disable' | grep -q '^OK'"
check "zerotier-one stopped" w running 0 15
check "no zerotier-one left" bash -c "! remote 'pidof zerotier-one'"
qa_done
