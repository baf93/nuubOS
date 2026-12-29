#!/bin/sh
# Host test: nuubos-capabilities reads what a console has from its device tree.
# With the built device trees at hand, every H700 console too.
# Run: sh package/nuubos/nuubos-notify/tests/capabilities.sh
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../../../.." && pwd)"
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
cc -D_GNU_SOURCE -Wall -Wextra -Werror -o "$T/c" "$HERE/../src/capabilities.c" || { echo "[FAIL] build"; exit 1; }
FAIL=0
is() # WHAT TREE CONF EXPECTED
{
    rm -f "$T/out"; rm -rf "$T/mp"; "$T/c" "$2" "$3" "$T/out" "$T/mp"
    DONGLES="$(ls "$T/mp" 2>/dev/null | tr '\n' ' ')"
    GOT="$(tr '\n' ' ' < "$T/out" 2>/dev/null)"
    if [ "$GOT" = "$4 " ]; then echo "[PASS] $1"; else echo "[FAIL] $1: '$GOT', expected '$4 '"; FAIL=1; fi
}
D="$T/dt"
mkdir -p "$D/soc/mmc@1/wifi@1" "$D/soc/serial@2/bluetooth" "$D/soc/tv" "$D/lid/switch" "$D/motor"
for i in 0 1 2 3; do mkdir -p "$D/joy/axis@$i"; done
printf 'a,b\0adc-joystick\0' > "$D/joy/compatible"
printf 'hdmi-connector\0' > "$D/soc/tv/compatible"
printf '\0\0\0\005' > "$D/lid/switch/linux,input-type"
printf '\0\0\0\0' > "$D/lid/switch/linux,code"
printf 'sleep-led\0rumble\0' > "$D/motor/pwm-names"
own() # WHAT EXPECTED: which kinds of USB radio keep their drivers out
{
    if [ "$DONGLES" = "$2" ]; then echo "[PASS] $1"; else echo "[FAIL] $1: '$DONGLES', expected '$2'"; FAIL=1; fi
}
is "everything" "$D" /dev/null "wifi=1 bluetooth=1 hdmi=1 sticks=2 lid=1 vibration=1 hypersleep=0 faststart=0"
own "radios of its own: no USB ones" "no-bluetooth-dongles.conf no-wifi-dongles.conf "
printf 'disabled\0' > "$D/soc/status"
is "switched off with what is below" "$D" /dev/null "wifi=0 bluetooth=0 hdmi=0 sticks=2 lid=1 vibration=1 hypersleep=0 faststart=0"
printf 'X=1\nHAS_WIFI=1\nHAS_LID=0\nHAS_HYPERSLEEP=1\n' > "$T/conf"
is "platform.conf wins" "$D" "$T/conf" "wifi=1 bluetooth=0 hdmi=0 sticks=2 lid=0 vibration=1 hypersleep=1 faststart=0"
own "no radio in the tree, a USB one in platform.conf: the drivers may load" ""
rm -f "$T/out"; "$T/c" "$T/none" /dev/null "$T/out" "$T/mp"
if [ -e "$T/out" ]; then echo "[FAIL] no tree, yet a file"; FAIL=1; else echo "[PASS] no tree, no file"; fi
C="$ROOT/board/nuubos/platform/h700/rootfs-overlay/usr/lib/nuubos/platform.conf"
for b in "$ROOT"/output/h700/images/sun50i-h700-anbernic-*.dtb; do
    [ -e "$b" ] || { echo "[SKIP] no built device trees"; break; }
    n="${b##*anbernic-}"; n="${n%.dtb}"; n="${n%-v2-panel}"; n="${n%-rev6-panel}"
    w=1 s=0 l=0
    case "$n" in
        rg35xx-2024 | rg28xx) w=0 ;;
        rg34xx-sp) s=2 l=1 ;;
        rg35xx-sp | rg-sp) l=1 ;;
        rg40xx-v) s=1 ;;
        rg35xx-h | rg35xx-pro | rg40xx-h | rgcubexx) s=2 ;;
    esac
    rm -rf "$T/fs"
    python3 -I - "$b" "$T/fs" <<'P'
# A device tree blob as the folders the kernel shows.
import os, struct, sys
d = open(sys.argv[1], 'rb').read()
at, names = struct.unpack_from('>II', d, 8)
path = [sys.argv[2]]
first = True
while True:
    t, = struct.unpack_from('>I', d, at); at += 4
    if t == 1:
        e = d.index(b'\0', at); name = d[at:e].decode(); at = (e + 4) & ~3
        if not first: path.append(name)
        first = False
        os.makedirs('/'.join(path), exist_ok=True)
    elif t == 2:
        if len(path) == 1: break
        path.pop()
    elif t == 3:
        n, o = struct.unpack_from('>II', d, at); at += 8
        o += names
        open('/'.join(path) + '/' + d[o:d.index(b'\0', o)].decode(), 'wb').write(d[at:at + n]); at = (at + n + 3) & ~3
    elif t == 9: break
P
    is "${b##*anbernic-}" "$T/fs" "$C" "wifi=$w bluetooth=$w hdmi=1 sticks=$s lid=$l vibration=1 hypersleep=1 faststart=1"
done
# The Wi-Fi drivers kept out are the ones the kernel is built with.
D="$ROOT/board/nuubos/platform/h700/linux-dongles.fragment"
WANT="$(sed -n 's/^CONFIG_\(MT[0-9A-Zx]*U\|RT2800USB\|RTL8XXXU\|RTW8[89]_[0-9A-Z]*U\)=m$/\1/p' "$D" | tr 'A-Z' 'a-z' | sort | tr '\n' ' ')"
GOT="$(sed -n 's/^blacklist //p' "$HERE/../src/no-wifi-dongles.conf" | sort | tr '\n' ' ')"
if [ -n "$WANT" ] && [ "$WANT" = "$GOT" ]; then echo "[PASS] one list of USB Wi-Fi drivers"; else echo "[FAIL] USB Wi-Fi drivers: '$WANT' built, '$GOT' kept out"; FAIL=1; fi
# It lost the built-in Wi-Fi after a sleep; some USB driver selects it.
V="$(sed -n 's/^BR2_LINUX_KERNEL_CUSTOM_VERSION_VALUE="\(.*\)"$/\1/p' "$ROOT/board/nuubos/platform/h700/platform.config")"
C="$ROOT/output/h700/build/linux-$V/.config"
if [ ! -e "$C" ]; then echo "[SKIP] no built kernel"
elif grep -q '^CONFIG_MAC80211_LEDS=y' "$C"; then echo "[FAIL] the kernel has MAC80211_LEDS"; FAIL=1
else echo "[PASS] no MAC80211_LEDS"; fi
exit "$FAIL"
