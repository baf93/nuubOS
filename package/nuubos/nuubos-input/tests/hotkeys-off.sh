#!/bin/sh
# Host test for inputd's game hotkeys: "off" leaves an action without a chord
# (TraceFractal, 2026-12-31), the next list brings it back.
# Run: sh package/nuubos/nuubos-input/tests/hotkeys-off.sh
S="$(cd "$(dirname "$0")/../src" && pwd)/inputd.c"
T="$(mktemp -d)"
trap 'rm -rf "${T:?}"' EXIT
{ printf '#include <stdio.h>\n#include <linux/input.h>\n#include <string.h>\n#include <stdbool.h>\n#define log_message(...) ((void)0)\n'
  sed -n '/^enum pad_control {/,/^};/p; /^struct pad_control_def {/,/^};/p; /^#define PAD_AXIS_FIRST/p; /pad_controls\[.*= {/,/^};/p; /^struct game_hotkey {/,/^};/p; /^#define GAME_HOTKEY_COUNT/p; /^static const struct game_hotkey default_game_hotkeys/,/^};/p; /^static struct game_hotkey game_hotkeys\[/p; /^static void reset_game_hotkeys(/,/^}/p; /^static void set_game_hotkeys(/,/^}/p' "$S"
  cat <<'C'
static int of(const char *a) {
	for (int i = 0; i < GAME_HOTKEY_COUNT; i++)
		if (!strcmp(game_hotkeys[i].action, a)) return game_hotkeys[i].control;
	return -9;
}
int main(void) {
	int bad = 0;
	set_game_hotkeys("screenshot=off quit=off save_state=l1 load_state=what");
	if (of("screenshot") != -1 || of("quit") != -1) bad++, puts("[FAIL] off not kept");
	if (of("save_state") != PAD_L1) bad++, puts("[FAIL] control not set");
	if (of("load_state") != PAD_L1) bad++, puts("[FAIL] unknown word not ignored");
	set_game_hotkeys("quit=settings");
	if (of("screenshot") != PAD_L2 || of("quit") != PAD_START) bad++, puts("[FAIL] off not undone");
	if (!bad) puts("[PASS] hotkeys off");
	return bad != 0;
}
C
} > "$T/t.c"
# Every place that looks a control up must expect "off".
[ "$(grep -c 'src\[game_hotkeys' "$S")" = "$(grep -c 'control >= 0)$' "$S")" ] || { echo "[FAIL] a control used without the off check"; exit 1; }
cc -std=gnu17 -O1 -o "$T/t" "$T/t.c" && "$T/t"
