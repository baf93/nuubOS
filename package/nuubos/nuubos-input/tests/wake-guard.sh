#!/bin/sh
# Host test for the guards of the keys that wake the console: nuubos-suspend
# (which guard is kept) and inputd (which events it takes).
# Run: sh package/nuubos/nuubos-input/tests/wake-guard.sh
R="$(cd "$(dirname "$0")/../../../.." && pwd)"
S="$R/package/nuubos/nuubos-input/src/inputd.c"
P="$R/board/nuubos/common/rootfs-overlay/usr/sbin/nuubos-suspend"
T="$(mktemp -d)"; trap 'rm -rf "${T:?}"' EXIT
FAIL=0
ck() { if [ "$2" = "$3" ]; then :; else echo "[FAIL] $1: '$2' instead of '$3'"; FAIL=1; fi; }
{ cat <<'C'
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
static void log_message(const char *f, ...) { (void)f; }
C
  grep '^#define WAKE_GUARD_PRESS_S' "$S"
  sed -n '/^static bool wake_guard_takes(/,/^}/p' "$S"
  echo 'int main(int c, char **v) { (void)c; puts(wake_guard_takes(v[1], atoi(v[2])) ? "taken" : "through"); return 0; }'
} > "$T/t.c"
cc -Wall -Werror -o "$T/takes" "$T/t.c" || exit 1
now() { awk -v d="$1" '{ printf "awake %.2f\n", $1 - d }' /proc/uptime > "$T/m"; }
there() { [ -e "$T/m" ] && echo yes || echo no; }
ck "no guard" "$("$T/takes" "$T/m" 1)" through
echo 57 > "$T/m"; ck "asleep: the press that wakes" "$("$T/takes" "$T/m" 1)" taken
now 0; ck "press at the wake" "$("$T/takes" "$T/m" 1)" taken
now 5; ck "release of a long press" "$("$T/takes" "$T/m" 0)" taken; ck "repeat of a long press" "$("$T/takes" "$T/m" 2)" taken; ck "guard still there" "$(there)" yes
ck "new press" "$("$T/takes" "$T/m" 1)" through; ck "guard gone" "$(there)" no; ck "its release" "$("$T/takes" "$T/m" 0)" through
# nuubos-suspend: kept with the time when the key's interrupt fired, else gone.
{ echo 'suspend_log() { :; }'; sed -n '/^resolve_wake_guard()/,/^}/p' "$P"; echo 'resolve_wake_guard "$@"'; } > "$T/r"
echo 3 > "$T/m"; sh "$T/r" POWER "$T/m" 3 4; ck "kept" "$(cut -d' ' -f1 "$T/m")" awake; ck "fresh" "$("$T/takes" "$T/m" 1)" taken
echo 3 > "$T/m"; sh "$T/r" POWER "$T/m" 3 3; ck "another key woke it" "$(there)" no
echo 3 > "$T/m"; sh "$T/r" POWER "$T/m" unknown 3; ck "not known" "$(there)" no
[ "$FAIL" = 0 ] && echo "[PASS] wake-guard"
exit "$FAIL"
