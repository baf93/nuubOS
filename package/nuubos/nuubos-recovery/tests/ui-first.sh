#!/bin/sh
# Host test for the boot order of nuubUI without labwc: S05nuubos-ui-first,
# S13nuubos-ui-early, S50nuubos-ui and nuubos-ui-launch in a made-up root.
# Run: sh package/nuubos/nuubos-recovery/tests/ui-first.sh
O="$(cd "$(dirname "$0")/../../../../board/nuubos/common/rootfs-overlay" && pwd)"
C="$(cd "$(dirname "$0")/../../nuubos-splash/src" && pwd)"
T="$(mktemp -d)"
trap 'rm -rf "${T:?}"' EXIT
FAIL=0
ck() { if eval "$2"; then :; else echo "[FAIL] $1"; FAIL=1; fi; }
mkdir -p "$T/run/nuubos" "$T/usr/bin" "$T/etc/init.d" "$T/sys/devices/system/cpu/cpufreq/policy0" "$T/root"
for f in etc/init.d/S05nuubos-ui-first etc/init.d/S13nuubos-ui-early etc/init.d/S50nuubos-ui usr/bin/nuubos-ui-launch etc/init.d/S08nuubos-charge; do
	sed "s#\(^\|[^A-Za-z0-9._\$]\)/\(run\|usr\|etc\|sys\|root\)/#\1$T/\2/#g; s#pidof labwc#test -e $T/labwc#" "$([ -e "$O/$f" ] && echo "$O/$f" || echo "$C/${f##*/}")" > "$T/$f"
	chmod +x "$T/$f"
done
prog() { { echo '#!/bin/sh'; echo "T='$T'"; cat; } > "$T/usr/bin/$1"; chmod +x "$T/usr/bin/$1"; }
prog nuubos-ui-direct <<'P'
case $1 in
wanted) [ -e "$T/on" ] ;;
running) [ -e "$T/up" ] ;;
run) echo direct >> "$T/log"; [ -e "$T/bad" ] && exit 1; touch "$T/up"; sleep 1; rm -f "$T/up" ;;
esac
P
prog nuubos-charge <<'P'
[ -e "$T/charging" ] && exit 10; exit 0
P
for f in S47nuubos-inputd S48nuubos-status S07nuubos-rgb S49nuubos-lightingd; do printf '#!/bin/sh\necho %s >> "%s/in"\n' "$f" "$T" > "$T/etc/init.d/$f"; chmod +x "$T/etc/init.d/$f"; done
prog labwc <<'P'
echo "labwc udev=$([ -e "$T/udev" ] && echo 1 || echo 0)" >> "$T/log"
P
G="$T/sys/devices/system/cpu/cpufreq/policy0/scaling_governor"
s() { "$T/etc/init.d/$1" start; }
# S03nuubos-state, then S05: Home on screen before S05 looks.
first() { s0="$T/etc/init.d/S05nuubos-ui-first"; "$s0" early; sleep 0.1; touch "$T/run/nuubos/ui-ready"; "$s0" start; rm -f "$T/run/nuubos/ui-ready"; }
clean() { sleep 1.3; rm -rf "$T/run/nuubos" "$T/early" "$T/log" "$T/udev" "$T/bad" "$T/charging"; mkdir -p "$T/run/nuubos"; echo performance > "$G"; echo schedutil > "$T/run/nuubos/boot-governor"; }

clean
first; sleep 0.2
ck "labwc product: nothing at S05" '[ ! -e "$T/log" ]'
touch "$T/udev"; s S13nuubos-ui-early; sleep 0.3
ck "labwc at S13" 'grep -qx "labwc udev=1" "$T/log"'

touch "$T/on"; clean
first; sleep 0.3
s S08nuubos-charge
ck "without labwc: before the services, at full speed" 'grep -qx direct "$T/log" && [ "$(cat "$G")" = performance ]'
ck "buttons, clock and battery before Home shows, the LEDs with it" '[ "$(cat "$T/in" | tr "\n" " ")" = "S47nuubos-inputd S48nuubos-status S07nuubos-rgb S49nuubos-lightingd " ]'
s S13nuubos-ui-early; s S50nuubos-ui; sleep 0.2
ck "started once" '[ "$(wc -l < "$T/log")" = 1 ]'
ck "full speed until Home is there" '[ "$(cat "$G")" = performance ]'
touch "$T/run/nuubos/ui-ready"; sleep 0.4
ck "then the old governor" '[ "$(cat "$G")" = schedutil ]'

clean
"$T/etc/init.d/S05nuubos-ui-first" early; (sleep 0.6; touch "$T/run/nuubos/ui-ready") &
sleep 0.1; s S05nuubos-ui-first
ck "the rest of the boot waits for Home" '[ -e "$T/run/nuubos/ui-ready" ]'

clean; touch "$T/charging"
first; sleep 0.2
s S08nuubos-charge
ck "charge screen: nothing at S05, not at full speed" '[ ! -e "$T/log" ] && [ "$(cat "$G")" = schedutil ]'
s S13nuubos-ui-early; sleep 0.2
ck "charge screen left: at S13" 'grep -qx direct "$T/log"'

clean; touch "$T/bad"
first; sleep 0.4
ck "it fails before udev: labwc waits" '! grep -q labwc "$T/log"'
touch "$T/udev"; s S13nuubos-ui-early; sleep 0.4
ck "and starts after it" 'grep -qx "labwc udev=1" "$T/log"'
clean

[ "$FAIL" = 0 ] && echo "[PASS] ui-first"
exit "$FAIL"
