#!/bin/sh
# Host test: sleep_is_hyper() of systemd.c: which sleep the lid can end.
# A console without HyperSleep (nuubos-capabilities) never gets the one where
# the lid does not wake it.
# Run: sh package/nuubos/nuubos-system/tests/sleep-mode.sh
HERE="$(cd "$(dirname "$0")" && pwd)"
SRC="$HERE/../src/systemd.c"
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
{
    echo '#include <stdbool.h>
#include <stdio.h>
struct runtime_state { struct { bool hypersleep, lid_wake; } cfg; bool no_hypersleep, lid_deep; };'
    sed -n '/^static bool hyper_on(/,/^}$/p; /^static bool sleep_is_hyper(.*)$/,/^}$/p' "$SRC"
    echo 'static int bad;
static void ck(const char *what, bool hs, bool lw, bool none, bool deep, bool lid, bool want)
{
	struct runtime_state st = { { hs, lw }, none, deep };
	bool ok = sleep_is_hyper(&st, lid) == want;

	printf("[%s] %s\n", ok ? "PASS" : "FAIL", what);
	bad |= !ok;
}
int main(void)
{
	ck("power key: HyperSleep", 1, 1, 0, 0, 0, 1);
	ck("lid: a sleep it can end", 1, 1, 0, 0, 1, 0);
	ck("lid closed for long: HyperSleep", 1, 1, 0, 1, 1, 1);
	ck("lid wake off: HyperSleep", 1, 0, 0, 0, 1, 1);
	ck("HyperSleep off", 0, 1, 0, 1, 0, 0);
	ck("console without it: power key", 1, 1, 1, 0, 0, 0);
	ck("console without it: lid closed for long", 1, 1, 1, 1, 1, 0);
	ck("console without it: lid wake off", 1, 0, 1, 0, 1, 0);
	return bad;
}'
} > "$T/t.c"
cc -Wall -Wextra -Werror -o "$T/t" "$T/t.c" || { echo "[FAIL] build"; exit 1; }
"$T/t"
