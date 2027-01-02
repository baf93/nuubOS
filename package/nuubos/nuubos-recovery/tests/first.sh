#!/bin/sh
# Host test for nuubos-first: when Home may start before every script, and as
# whom. Run: sh package/nuubos/nuubos-recovery/tests/first.sh
D="$(cd "$(dirname "$0")/.." && pwd)"
T="$(mktemp -d)"; trap 'rm -rf "${T:?}"' EXIT
FAIL=0
A=aaaaaaaa-0000-4000-8000-000000000001 B=bbbbbbbb-0000-4000-8000-000000000002
ck() { if [ "$2" = "$3" ]; then :; else echo "[FAIL] $1: '$2' instead of '$3'"; FAIL=1; fi; }
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror "$D/src/first.c" -o "$T/first" || exit 1
export NUUBOS_ROOT="$T/r"
new() # login mode, users...
{
	rm -rf "${T:?}/r"; mkdir -p "$T/r/proc" "$T/r/dev" "$T/r/run" "$T/r/state/config" "$T/r/state/update" "$T/r/state/recovery"
	echo "root=/dev/mmcblk0p5 rw" > "$T/r/proc/cmdline"
	truncate -s 8M "$T/r/state.img"; mkfs.ext4 -q "$T/r/state.img" || exit 1
	printf 'NUUBOS_CONFIG_VERSION=6\nUSER_LOGIN_MODE=%s\nSETUP_COMPLETE=1\nDEFAULT_USER=%s\n' "$1" "$A" > "$T/r/state/config/nuubos.conf"
	shift; for u; do mkdir -p "$T/r/state/users/$u"; : > "$T/r/state/users/$u/profile.conf"; done
	mkdir -p "$T/r/state/users/default"
}
go() { "$T/first"; [ -e "$T/r/run/nuubos/home-first" ] && echo yes || echo no; }
who() { cat "$T/r/run/nuubos/user/active" 2>/dev/null; }
new AUTO $A; ck "one user" "$(go)" yes; ck "who" "$(who)" $A
new DEFAULT $A $B; ck "default" "$(go)" yes; ck "default who" "$(who)" $A
new SELECT $A $B; ck "to be chosen" "$(go)" yes; ck "nobody yet" "$(who)" ""
new AUTO $B; ck "default user missing" "$(go)" no
new AUTO $A; rm "$T/r/state/users/$A/profile.conf"; ck "broken profile" "$(go)" no
new AUTO $A; sed -i s/COMPLETE=1/COMPLETE=0/ "$T/r/state/config/nuubos.conf"; ck "initial setup" "$(go)" no
new AUTO $A; sed -i s/VERSION=6/VERSION=5/ "$T/r/state/config/nuubos.conf"; ck "old settings" "$(go)" no
for f in recovery/safe-mode recovery/pending-reset diagnostics/boots; do
	new AUTO $A; mkdir -p "$T/r/state/diagnostics"; echo 1 > "$T/r/state/$f"; ck "$f" "$(go)" no
done
new AUTO $A; echo a > "$T/r/state/update/trying"; ck "update on trial" "$(go)" no
new AUTO $A; mkdir -p "$T/r/var/lib/nuubos-update"; : > "$T/r/var/lib/nuubos-update/restoring"; ck "rollback" "$(go)" no
new AUTO $A; echo 1 > "$T/r/state/recovery/ui-direct-tries"; ck "one failed start" "$(go)" yes
new AUTO $A; echo 2 > "$T/r/state/recovery/ui-direct-tries"; ck "two failed starts" "$(go)" no
# Switched on by the charger, only to charge: not a start, however often.
new AUTO $A; for i in 1 2 3; do ck "charging $i" "$(NUUBOS_TEST_CHARGING=1 go)" no; done
ck "charging is not a failed start" "$(cat "$T/r/state/recovery/ui-direct-tries" 2>/dev/null)" ""; ck "and Home after it" "$(go)" yes
new AUTO $A; : > "$T/r/state/ui-labwc"; ck "labwc" "$(go)" no
new AUTO $A; echo "root=/dev/sda1" > "$T/r/proc/cmdline"; ck "other disk" "$(go)" no
# e2fsck has work to do: the usual way.
new AUTO $A; debugfs -w -R "ssv state 0" "$T/r/state.img" 2>/dev/null; ck "not closed" "$(go)" no
new AUTO $A; debugfs -w -R "feature needs_recovery" "$T/r/state.img" >/dev/null 2>&1; ck "journal to replay" "$(go)" no
new AUTO $A; debugfs -w -R "ssv error_count 3" "$T/r/state.img" 2>/dev/null; ck "errors" "$(go)" no
new AUTO $A; truncate -s 100 "$T/r/state.img"; ck "no file system" "$(go)" no
# The user's brightness before anything is on the panel.
light() # set, max
{
	new AUTO $A; L="$T/r/sys/class/backlight/panel"; mkdir -p "$L"; echo "$2" > "$L/max_brightness"; echo "$2" > "$L/brightness"
	[ -z "$1" ] || echo "DISPLAY_BRIGHTNESS=$1" >> "$T/r/state/config/nuubos.conf"
	go >/dev/null; cat "$L/brightness"
}
ck "brightness 35 %" "$(light 35 100)" 35; ck "brightness of 255 steps" "$(light 50 255)" 128
ck "1 %: not so low that the panel stays dark" "$(light 1 100)" 2
ck "brightness never set" "$(light "" 100)" 60; ck "on or off only" "$(light 35 1)" 1
# The light waits for the logo's picture, not for ever.
new AUTO $A; L="$T/r/sys/class/backlight/panel"; mkdir -p "$L"; echo 100 > "$L/max_brightness"; echo 0 > "$L/brightness"
NUUBOS_LIGHT_MS=3000 "$T/first" & sleep 0.5; ck "dark without a picture" "$(cat "$L/brightness")" 0
: > "$T/r/run/nuubos/splash-shown"; wait; ck "lit with the picture" "$(cat "$L/brightness")" 60
new AUTO $A; mkdir -p "$L"; echo 100 > "$L/max_brightness"; echo 0 > "$L/brightness"
NUUBOS_LIGHT_MS=100 "$T/first"; ck "lit without a logo" "$(cat "$L/brightness")" 60
# Home started here, the supervisor takes it over.
home() { new AUTO $A; mkdir -p "$T/r/usr/bin"; printf '#!/bin/sh\n%s\n' "$1" > "$T/r/usr/bin/nuubui-home"; chmod +x "$T/r/usr/bin/nuubui-home"; ck "$1" "$(go)" yes; }
R="$T/r/run/nuubos"
home 'echo "$NUUBOS_UI_OUTPUT $NUUBOS_COMPOSITOR $NUUBOS_UI_WARM"; [ -p "$XDG_RUNTIME_DIR/../ui-control" ] || exit 9; exit 7'
"$T/first" attach; ck "its end passed on" $? 7
ck "its surroundings" "$(cat "$R/ui-direct.log")" "kms none $T/r/state/cache/ui-warm"
ck "counted as failed until steady" "$(cat "$T/r/state/recovery/ui-direct-tries")" 1
ck "taken over once" "$(ls "$R/ui-early.pid" 2>/dev/null)" ""
home 'exec sleep 20'
"$T/first" attach & P=$!; sleep 0.3; kill "$P"; wait "$P"; ck "stopped in order" $? 143
home 'kill -9 $$'
"$T/first" attach; ck "killed" $? 137
home 'exec sleep 20'
# The whole chain: the first Home is not started twice, the next one is the supervisor's.
echo '#!/bin/sh
echo again >> "$NUUBOS_ROOT/again"; exit 0' > "$T/next"; chmod +x "$T/next"
NUUBOS_FIRST="$T/first" NUUBOS_COMPOSITOR=none NUUBOS_UI_BIN="$T/next" sh "$D/src/nuubos-ui-supervisor" 2>/dev/null & P=$!
sleep 0.3; H="$(pgrep -f 'sleep 20' | tail -1)"; ck "one Home" "$(cat "$T/r/again" 2>/dev/null)" ""
kill -SEGV "$H"; wait "$P"; ck "after a crash" $? 0; ck "a new one" "$(cat "$T/r/again")" again
[ "$FAIL" = 0 ] && echo "[PASS] first"
exit "$FAIL"
