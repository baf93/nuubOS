#!/bin/sh
# Host test: the charge screen shows the percentage nuubOS shows while it
# runs (voltage), not the gauge's, and holds the charge limit on it.
# Run: sh package/nuubos/nuubos-splash/tests/charge-level.sh
HERE="$(cd "$(dirname "$0")" && pwd)"
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
FAIL=0
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror $(pkg-config --cflags libdrm) -I"$HERE/../../nuubos-status/src" -I"$HERE/../../nuubos-notify/src" \
    "$HERE/../src/nuubos-charge.c" -o "$T/charge" $(pkg-config --libs libdrm) -lm || exit 1
mkdir -p "$T/s/battery" "$T/s/usb"; echo 1 > "$T/s/usb/online"
ck() { # NAME WANT("percent full limit threshold") LIMIT SECONDS [CURVE]
    got="$("$T/charge" --level "$T/s" "$T/model" "${5:-/nonexistent}" "$3" "$4")"
    [ "$got" = "$2" ] || { echo "[FAIL] $1: $got, not $2"; FAIL=1; }
}
bat() { # STATUS GAUGE UV UA
    echo "$1" > "$T/s/battery/status"; echo "$2" > "$T/s/battery/capacity"
    echo "$3" > "$T/s/battery/voltage_now"; echo "$4" > "$T/s/battery/current_now"
}
printf 'Anbernic RG34XX-SP\0' > "$T/model"
# 3.860 V open circuit = 80 % on this model's curve, the gauge says 50.
bat Charging 50 3980000 1500000
ck "the percentage of nuubOS, not the gauge's" "80 0 100 100" 100 0
ck "no change over time at the same voltage" "80 0 100 100" 100 60
ck "at the limit: full, charging held at the gauge" "80 1 80 50" 80 0
ck "below the limit: the gauge plus what is missing" "80 0 90 60" 90 0
bat Full 100 4150000 0
ck "a complete charge is 100 %" "100 1 100 100" 100 0
bat Full 88 3860000 0
ck "held by the limit is not 100 %" "80 1 80 88" 80 0
bat Charging 50 -1 0
ck "no voltage: the gauge" "50 0 100 100" 100 0
# The curve this console learned (20 mV lower everywhere): more charge.
bat Charging 50 3980000 1500000
printf 'model=Anbernic RG34XX-SP\nruns=2\nlast_run=x\ncurve=3080,3365,3405,3445,3485,3505,3520,3535,3560,3585,3600,3620,3650,3685,3725,3780,3840,3900,3965,4015,4080\n' > "$T/curve"
ck "the learned curve" "82 0 100 100" 100 0 "$T/curve"
printf 'Other\0' > "$T/model"
ck "another model's learned curve is not used: the mean one" "75 0 100 100" 100 0 "$T/curve"
exit $FAIL
