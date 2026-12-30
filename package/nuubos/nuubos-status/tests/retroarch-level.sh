#!/bin/sh
# RetroArch shows the top bar's battery level (its patch 0023): the function,
# taken out of the patch, on a file of statusd's; the gauge's level without it.
set -eu
HERE="$(cd "$(dirname "$0")" && pwd)"; ROOT="$HERE/../../../.."
T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
PATCH="$ROOT/package/libretro/retroarch/0023-nuubos-battery-level-of-the-top-bar.patch"
file="$(sed -n 's/^+#define NUUBOS_LEVEL_FILE "\(.*\)"/\1/p' "$PATCH")"
[ "$file" = /run/nuubos/statusd.state ] && grep -q 'STATE_FILE RUNTIME_DIR "/statusd.state"' "$HERE/../src/statusd.c" &&
    grep -q 'BATTERY_PERCENT=%d' "$HERE/../src/statusd.c" || { echo "FAIL: not statusd's file"; exit 1; }
{ echo '#include <stdio.h>'; echo '#include <stdlib.h>'; echo "#define NUUBOS_LEVEL_FILE \"$T/state\""
  sed -n '/^+static int nuubos_battery_level/,/^+}/s/^+//p' "$PATCH"
  echo 'int main(int c, char **v) { (void)c; printf("%d\n", nuubos_battery_level(atoi(v[1]))); return 0; }'; } > "$T/t.c"
cc -Wall -Wextra -Werror -o "$T/t" "$T/t.c"
is() { [ "$("$T/t" 34)" = "$1" ] || { echo "FAIL: $2"; exit 1; }; echo "ok: $2"; }
is 34 "no file: the gauge"
printf 'STATUS_VERSION=1\nTIME=10:00\nBATTERY_PERCENT=71\nBATTERY_STATE=x\n' > "$T/state"; is 71 "the top bar's level"
printf 'BATTERY_PERCENT=-1\n' > "$T/state"; is 34 "unknown there: the gauge"
printf 'TIME=10:00\n' > "$T/state"; is 34 "no line: the gauge"
