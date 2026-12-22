#!/bin/sh
# Host test for nuubos-errlog: from a file of /dev/kmsg records it keeps
# only the errors (not the boot's probe warnings nor printk rate-limit
# notes), each with the lines before it, one header per start, nothing
# at all for a quiet start; the file halves past its cap.
# Run: sh package/nuubos/nuubos-recovery/tests/errlog.sh
HERE="$(cd "$(dirname "$0")" && pwd)"
T="$(mktemp -d)"
trap 'rm -rf "${T:?}"' EXIT
FAIL=0
ck() { if eval "$2"; then :; else echo "[FAIL] $1"; FAIL=1; fi; }

${CC:-cc} -std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -O2 \
    "$HERE/../src/errlog.c" -o "$T/errlog" || { echo "[FAIL] build"; exit 1; }

cat > "$T/k1" <<'EOF'
4,10,2000000,-;sunxi-mmc 4021000.mmc: card claims to support voltages below defined range
6,11,3000000,-;panfrost 1800000.gpu: clock rate = 432000000
6,12,600000000,-;input: nuubOS Gamepad as /devices/virtual/input/input7
 SUBSYSTEM=input
4,13,617000000,-;panfrost_gem_shrinker_scan: 117 callbacks suppressed
6,14,617100000,-;Purging 962560 bytes
6,15,700000000,-;PPSSPPSDL[1234]: unhandled level 2 translation fault (11) at 0x00000000, esr 0x92000006
4,16,700000100,-;CPU: 2 PID: 1234 Comm: PPSSPPSDL
3,17,800000000,-;panfrost 1800000.gpu: gpu sched timeout, js=1, config=0x7300, status=0x58
EOF
"$T/errlog" "$T/errors.log" "$T/k1"
L="$T/errors.log"
ck "one header" '[ "$(grep -c "^=== start" "$L")" = 1 ]'
ck "boot probe warning not an error" '! grep -q "^! .*card claims" "$L"'
ck "rate-limit note not an error" '! grep -q "^! .*callbacks suppressed" "$L"'
ck "segfault kept as error" 'grep -q "^! .*PPSSPPSDL\[1234\]: unhandled level 2" "$L"'
ck "context before it kept" 'grep -q "^  .*Purging 962560" "$L"'
ck "warning after boot kept" 'grep -q "^! .*Comm: PPSSPPSDL" "$L"'
ck "GPU timeout kept" 'grep -q "^! .*gpu sched timeout" "$L"'
ck "continuation lines dropped" '! grep -q "SUBSYSTEM=" "$L"'
ck "context not repeated" '[ "$(grep -c "Purging 962560" "$L")" = 1 ]'

# A quiet start writes nothing, not even a header.
printf '6,1,1000000,-;Booting Linux\n6,2,9000000,-;all good\n' > "$T/k2"
s1="$(wc -c < "$L")"
"$T/errlog" "$L" "$T/k2"
ck "quiet start writes nothing" '[ "$(wc -c < "$L")" = "$s1" ]'

# A second start with an error: second header, appended.
printf '3,1,20000000,-;mmc0: error -110 whilst initialising SD card\n' > "$T/k3"
"$T/errlog" "$L" "$T/k3"
ck "second start header" '[ "$(grep -c "^=== start" "$L")" = 2 ]'
ck "second start error" 'grep -q "^! .*error -110" "$L"'

# Past 512 KiB the file keeps its newer half.
yes "old line old line old line old line old line old line old line" | head -n 12000 > "$T/big.log"
"$T/errlog" "$T/big.log" "$T/k3"
ck "capped" '[ "$(wc -c < "$T/big.log")" -lt 300000 ]'
ck "new error kept after the cap" 'tail -n 1 "$T/big.log" | grep -q "error -110"'

[ "$FAIL" = 0 ] && echo "[PASS] errlog"
exit "$FAIL"
