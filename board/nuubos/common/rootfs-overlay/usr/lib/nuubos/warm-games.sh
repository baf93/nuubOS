#!/bin/sh
# After the boot, once Home is there: RetroArch and the graphics stack of the
# games are read into memory, so the first game does not wait for the card.
# It is the kernel's file cache: given back at once when something needs it.
# Not on a console with little memory (Mini Flip), where it would push out
# what is in use.
[ "$(awk '/^MemTotal:/{print int($2 / 1024)}' /proc/meminfo)" -ge 400 ] || exit 0
set -- /usr/bin/retroarch
[ -e /dev/dri/renderD128 ] && for F in /usr/lib/libvulkan_panfrost.so /usr/lib/libvulkan.so.1 /usr/lib/libEGL.so.1 /usr/lib/libGLESv2.so.2; do
    [ -e "$F" ] && set -- "$@" "$F"
done
for F in "$@"; do
    echo "$F"
    /lib/ld-linux-aarch64.so.1 --list "$F" 2>/dev/null | sed -n 's/.*=> \(\/[^ ]*\) (.*/\1/p'
done | sort -u | while read -r F; do
    # A game was started meanwhile: the card is for it.
    pidof retroarch PPSSPPSDL >/dev/null && exit 0
    nice -n 19 cat "$F" >/dev/null
done
