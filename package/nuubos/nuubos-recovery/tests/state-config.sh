#!/bin/sh
# Host test for S03nuubos-state's config and users: a lost or damaged
# nuubos.conf must never bring the initial setup back over existing users.
# Run: sh package/nuubos/nuubos-recovery/tests/state-config.sh
O="$(cd "$(dirname "$0")/../../../../board/nuubos/common/rootfs-overlay" && pwd)"
T="$(mktemp -d)"
trap 'rm -rf "${T:?}"' EXIT
FAIL=0
ck() { if eval "$2"; then :; else echo "[FAIL] $1"; FAIL=1; fi; }
# The functions only (everything before the start/stop part), on a test STATE.
sed -e '/^start_state()/,$d' -e 's#^\. /usr/lib/nuubos/.*##' \
    -e "s#^STATE_DIR=.*#STATE_DIR=$T/state#" -e "s#^USER_RUNTIME_DIR=.*#USER_RUNTIME_DIR=$T/run/user#" \
    -e "s#/run/nuubos#$T/run#g" "$O/etc/init.d/S03nuubos-state" > "$T/s03.sh"
C="$T/state/config/nuubos.conf"
fresh() { rm -rf "${T:?}/state" "${T:?}/run"; }
# start: S03's own order, in its own shell
start() { sh -c ". '$T/s03.sh'; prepare_layout && init_config && init_users" > "$T/out" 2>&1; }
user() { sh -c ". '$T/s03.sh'; prepare_layout; init_user_registry; create_initial_user" >/dev/null 2>&1; }

fresh; start; RC=$?
ck "new console: the initial setup" '[ $RC = 0 ] && grep -qx SETUP_COMPLETE=0 "$C" && [ ! -e "$T/run/user/active" ]'

fresh; user; ck "test user made" 'ls "$T"/state/users/*/profile.conf >/dev/null 2>&1'
rm -f "$C"; start; RC=$?
ck "config lost, one user: no setup, that user active" '[ $RC = 0 ] && grep -qx SETUP_COMPLETE=1 "$C" && [ -e "$T/run/user/active" ]'

for bad in empty zeros; do
	if [ $bad = empty ]; then : > "$C"; else head -c 300 /dev/zero > "$C"; fi
	start; RC=$?
	ck "$bad config: written again" '[ $RC = 0 ] && grep -qx NUUBOS_CONFIG_VERSION=6 "$C" && grep -qx SETUP_COMPLETE=1 "$C"'
	ck "$bad config: the damaged one kept aside" '[ -f "$T/state/recovery/nuubos.conf.damaged" ]'
done

user; N=$(ls -d "$T"/state/users/*/profile.conf | wc -l)
ck "two users" '[ "$N" = 2 ]'
rm -f "$C"; start; RC=$?
ck "config lost, two users: no setup, the picker" '[ $RC = 0 ] && grep -qx SETUP_COMPLETE=1 "$C" && grep -q "^DEFAULT_USER=.*-" "$C" && [ ! -e "$T/run/user/active" ]'

cp "$C" "$T/good"; start
ck "a good config is left as it is" 'cmp -s "$C" "$T/good"'
[ "$FAIL" = 0 ] && echo "[PASS] state config"
exit "$FAIL"
