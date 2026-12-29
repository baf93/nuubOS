#!/bin/sh
# screen.c on the host: the H700's two display pipes made up (kms.c), a TV
# plugged in and out, the hand-over at power off.
set -eu
D="$(cd "$(dirname "$0")" && pwd)"; SRC="$D/../src"; T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
echo HDMI_TV_SIGNAL=576i > "$T/conf-crt"
for k in all crt; do
gcc -std=gnu17 -g -O1 -Wall -Wextra -Wno-missing-field-initializers -fsanitize=address,undefined -DCONF="\"$T/conf-$k\"" \
	-include "$D/plug/kms.h" -I"$SRC/csrc" $(pkg-config --cflags libdrm) -o "$T/test-$k" "$D/plug/kms.c" "$SRC/csrc/screen.c" "$SRC/csrc/screenflat.c" -lpthread &
done
wait
# Beside each other: they mostly wait.
for t in panel tv old crt side flat; do
	mkdir "$T/$t"; ( cd "$T/$t"; "$T/test-$([ $t = crt ] && echo crt || echo all)" $t >out 2>log && echo 0 >rc || echo 1 >rc ) &
done
wait
bad=0
for t in panel tv old crt side flat; do cat "$T/$t/out"; [ "$(cat "$T/$t/rc")" = 0 ] || { cat "$T/$t/log"; bad=1; }; done
exit $bad
