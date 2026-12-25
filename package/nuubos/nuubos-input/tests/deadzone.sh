#!/bin/sh
# Host test for inputd's radial deadzone (GitHub #19): a stick pushed near a
# main direction keeps its angle, never snaps to it.
# Run: sh package/nuubos/nuubos-input/tests/deadzone.sh
S="$(cd "$(dirname "$0")/../src" && pwd)/inputd.c"
T="$(mktemp -d)"
trap 'rm -rf "${T:?}"' EXIT
{ printf '#include <stdio.h>\n#include <math.h>\n#include <stdlib.h>\n'
  grep -m1 '^#define PAD_AXIS_MAX' "$S"
  sed -n '/^static .*isqrt(/,/^}/p; /^static void radial_deadzone(/,/^}/p' "$S"
  cat <<'C'
int main(void) {
	int bad = 0, x, y;
	for (int deg = 0; deg < 360; deg++) for (int m = 30; m <= 100; m += 10) {
		double a = deg * M_PI / 180, r = PAD_AXIS_MAX * m / 100.0;
		radial_deadzone((int)(r * cos(a)), (int)(r * sin(a)), 20, &x, &y);
		double d = atan2(y, x) * 180 / M_PI - deg;
		while (d > 180) d -= 360;
		while (d < -180) d += 360;
		if (fabs(d) > 0.5) bad++;
	}
	if (bad) printf("[FAIL] %d directions bent\n", bad);
	radial_deadzone(PAD_AXIS_MAX / 10, PAD_AXIS_MAX / 10, 20, &x, &y);
	if (x || y) bad++, puts("[FAIL] not still inside the deadzone");
	radial_deadzone(PAD_AXIS_MAX, 0, 20, &x, &y);
	if (abs(x - PAD_AXIS_MAX) > 1) bad++, puts("[FAIL] not full at the end");
	if (!bad) puts("[PASS] radial deadzone");
	return bad != 0;
}
C
} > "$T/t.c"
cc -O1 -o "$T/t" "$T/t.c" -lm && "$T/t"
