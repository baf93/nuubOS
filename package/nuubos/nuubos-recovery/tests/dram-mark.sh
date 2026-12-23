#!/bin/sh
# Host test for nuubos-dram-mark and S04nuubos-dram-blob stop: the SPL's
# "DRAM trained" mark survives only a clean stop with Fast Startup on.
# Run: sh package/nuubos/nuubos-recovery/tests/dram-mark.sh
HERE="$(cd "$(dirname "$0")" && pwd)"
T="$(mktemp -d)"
trap 'rm -rf "${T:?}"' EXIT
FAIL=0
ck() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "[FAIL] $1: $2, expected $3"; FAIL=1; fi; }

${CC:-cc} -std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -O2 \
    "$HERE/../src/dram-mark.c" -o "$T/mark" || { echo "[FAIL] build"; exit 1; }
export NUUBOS_DRAM_MARK_MEM="$T/rtc" NUUBOS_DRAM_MARK_HELD="$T/held"
export NUUBOS_DRAM_MARK="$T/mark" NUUBOS_SYSTEM_CONF="$T/conf"
gp0() { od -An -tx1 -j256 -N4 "$T/rtc" | tr -d ' \n'; }
# set_gp0 BYTES (printf octal, little endian); a new start: /run is empty
set_gp0() { rm -f "$T/held"; head -c 4096 /dev/zero > "$T/rtc"; printf "$1" | dd of="$T/rtc" bs=1 seek=256 conv=notrunc 2>/dev/null; }
stop() { sh "$HERE/../src/S04nuubos-dram-blob" stop; }
ND='\001\000\104\116'; NDX=0100444e

echo 'EXPERIMENTAL_FAST_STARTUP=1' > "$T/conf"
set_gp0 "$ND"; "$T/mark" hold
ck "a start takes the mark away (a crash now trains)" "$(gp0)" 00000000
stop; ck "clean stop, Fast Startup on: given back" "$(gp0)" "$NDX"
set_gp0 "$ND"; "$T/mark" hold; "$T/mark" hold; stop
ck "hold twice, then clean stop" "$(gp0)" "$NDX"
set_gp0 '\000\000\000\000'; "$T/mark" hold; stop
ck "no mark at the start: none made up" "$(gp0)" 00000000
set_gp0 'RSUN'; "$T/mark" hold
ck "HyperSleep's flag untouched by hold" "$(gp0)" 5253554e
touch "$T/held"; "$T/mark" allow
ck "HyperSleep's flag untouched by allow" "$(gp0)" 5253554e
echo 'EXPERIMENTAL_FAST_STARTUP=0' > "$T/conf"
set_gp0 "$ND"; "$T/mark" hold; stop
ck "Fast Startup off: not given back" "$(gp0)" 00000000
rm "$T/conf"; set_gp0 "$ND"; "$T/mark" hold; stop
ck "no settings file: not given back" "$(gp0)" 00000000
"$T/mark" nope 2>/dev/null; ck "bad argument refused" "$?" 2
exit $FAIL
