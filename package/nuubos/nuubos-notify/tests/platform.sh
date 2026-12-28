#!/bin/sh
# Host test: platform.h finds the battery, the TV and the GPU's clock by what
# they are, whatever the SoC calls them; every platform has its platform.conf
# and nothing else in the sources names the H700's (docs/dev/platform.md).
# Run: sh package/nuubos/nuubos-notify/tests/platform.sh
HERE="$(cd "$(dirname "$0")" && pwd)"; ROOT="$HERE/../../../.."
T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT; FAIL=0
cat > "$T/t.c" <<'EOC'
#include "platform.h"
int main(void)
{
	char b[256];
	bool found = nuubos_battery(b, sizeof(b));
	printf("%s|%s|%s\n", found ? strrchr(b, '/') + 1 : "none", strstr(nuubos_hdmi("status"), "drm/") + 4, strstr(nuubos_gpu_clock("max_freq"), "devfreq/") + 8);
	return 0;
}
EOC
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -DNUUBOS_SYS="\"$T/sys\"" -I"$HERE/../src" "$T/t.c" -o "$T/t" || exit 1
ck() { got="$("$T/t")"; [ "$got" = "$2" ] && echo "[PASS] $1" || { echo "[FAIL] $1: $got, not $2"; FAIL=1; }; }
supply() { mkdir -p "$T/sys/class/power_supply/$1"; echo "$2" > "$T/sys/class/power_supply/$1/type"; [ -z "$3" ] || echo "$3" > "$T/sys/class/power_supply/$1/scope"; }
hdmi() { mkdir -p "$T/sys/class/drm/$1"; echo "$2" > "$T/sys/class/drm/$1/status"; }
ck "nothing there" "none|no-hdmi/status|no-gpu/max_freq"
supply axp20x-usb USB; supply axp20x-battery Battery; hdmi card0-DPI-1 connected; hdmi card0-HDMI-A-1 disconnected; mkdir -p "$T/sys/class/devfreq/1800000.gpu"
ck "H700" "axp20x-battery|card0-HDMI-A-1/status|1800000.gpu/max_freq"
supply a-controller Battery Device
ck "a controller's battery is not the console's" "axp20x-battery|card0-HDMI-A-1/status|1800000.gpu/max_freq"
rm -rf "$T/sys"; supply a-controller Battery Device; hdmi card1-HDMI-A-1 disconnected; hdmi card1-HDMI-A-2 connected
ck "another SoC: no battery, the TV on the second connector of card1" "none|card1-HDMI-A-2/status|no-gpu/max_freq"

for d in "$ROOT"/board/nuubos/platform/*/; do
    c="$d/rootfs-overlay/usr/lib/nuubos/platform.conf"
    ( . "$c" && for v in AUTO_CPU_MAX AUTO_GPU_MAX BATTERY_SAVER_CPU_MAX BATTERY_SAVER_GPU_MAX SCREEN_OFF_CPU_MAX GAME_CPU_STEPS THERMAL_K_PO THERMAL_K_PU POWER_KEY_IRQ; do
        eval "[ -n \"\$$v\" ]" || { echo "no $v"; exit 1; }; done ) && echo "[PASS] $(basename "$d"): platform.conf" || { echo "[FAIL] $(basename "$d"): platform.conf"; FAIL=1; }
done
# In code, not in comments; tests and the diagnostics' register dumps apart.
left="$(cd "$ROOT" && grep -rnE 'axp20x-(battery|usb|pek)|/dev/dri/card0|card0-HDMI|1800000\.gpu|scaling_max_freq.*[0-9]{6}' package/nuubos board/nuubos/common --include='*.c' --include='*.h' --include='*.rs' --include='*.sh' --include='S[0-9]*' --include='nuubos-*' \
    | grep -vE '/tests/|^[^:]*:[0-9]+:[[:space:]]*(//|/?\*|#)')"
[ -z "$left" ] && echo "[PASS] no H700 name left in the common sources" || { echo "[FAIL] H700 names in the common sources:"; echo "$left"; FAIL=1; }
exit $FAIL
