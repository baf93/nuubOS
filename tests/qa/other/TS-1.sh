# title: Tailscale for real: download, install, enable, sign-in link from the tailnet service, logout, disable, remove
# level: stable
# layer: D
# timeout: 600
# covers: daemon:tsd:LOGIN daemon:tsd:LOGOUT
qa_needs wifi
st0="$(remote 'nuubos-tsctl status')"
[ "$(kv installed <<<"$st0")" = 0 ] || qa_skip "Tailscale already installed by the user: not touched"
qa_restore 'nuubos-tsctl status | grep -q "^installed=1" && { nuubos-tsctl logout; nuubos-tsctl disable; nuubos-tsctl remove; }; true'
qa_touched "Tailscale installed for the test (no account connected), removed after"
w() { for _ in $(seq 1 "$3"); do [ "$(remote 'nuubos-tsctl status' | kv "$1")" = "$2" ] && return 0; sleep 1; done; return 1; }
check "install starts" bash -c "remote 'nuubos-tsctl install' | grep -q '^OK'"
check "installed (download from Tailscale, checksum verified)" w installed 1 300
qa_log "Tailscale $(remote 'nuubos-tsctl status' | kv version)"
check "enable" bash -c "remote 'nuubos-tsctl enable' | grep -q '^OK'"
check "tailscaled running" w running 1 30
check "login" bash -c "remote 'nuubos-tsctl login' | grep -q '^OK'"
url=""; for _ in $(seq 1 30); do url="$(remote 'nuubos-tsctl status' | kv auth_url)"; [ -n "$url" ] && break; sleep 1; done
check "sign-in link from the tailnet service (https://login.tailscale.com/...)" grep -q '^https://login.tailscale.com/' <<<"$url"
check "logout" bash -c "remote 'nuubos-tsctl logout' | grep -q '^OK'"
check "disable" bash -c "remote 'nuubos-tsctl disable' | grep -q '^OK'"
check "tailscaled stopped" w running 0 30
check "remove" bash -c "remote 'nuubos-tsctl remove' | grep -q '^OK'"
check "not installed any more" w installed 0 60
qa_done
