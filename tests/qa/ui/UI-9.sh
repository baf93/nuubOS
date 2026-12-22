# title: Color Temperature and Night Light: gamma ramp on the LCD (kernel 0117 + nuubos-nightlight), schedule, user values restored
# level: nightly
# layer: D
# timeout: 90
# Device-global settings: the user's values are read first and put back.
dctl() { remote "nuubos-displayctl $*" </dev/null; }
state() { remote 'cat /run/nuubos/nightlight.state 2>/dev/null' </dev/null | kv "$1"; }
wstate() { for _ in $(seq 1 8); do [ "$(state "$1")" = "$2" ] && return 0; sleep 1; done; return 1; }
export -f dctl state wstate
if ! remote 'nuubos-displayctl temperature-supported' </dev/null; then
    qa_skip "no gamma ramp on this screen (HDMI, or an old kernel)"
fi
check "nuubos-nightlight runs in the labwc session" remote 'pidof nuubos-nightlight'
t0="$(dctl temperature)"
n0="$(dctl night-light)"
m0="$(echo "$n0" | kv mode)"; s0="$(echo "$n0" | kv strength)"; a0="$(echo "$n0" | kv start)"; e0="$(echo "$n0" | kv end)"
qa_log "user values: ${t0} K, night light $m0 $s0 % $a0-$e0"
restore() {
    dctl temperature "$t0" >/dev/null; dctl night-light-strength "$s0" >/dev/null
    dctl night-light-schedule "$a0" "$e0" >/dev/null; dctl night-light "$m0" >/dev/null
}
trap restore EXIT

dctl night-light off >/dev/null
check "Color Temperature 5000 K applied" bash -c "dctl temperature 5000 >/dev/null && wstate temperature 5000"
check "Night Light on, 100 %: 2500 K, active" bash -c "dctl night-light-strength 100 >/dev/null && dctl night-light on >/dev/null && wstate temperature 2500 && wstate active 1"
# The LCD TCON's gamma table (readable only while gamma is off): white = 2500 K.
lut="$(remote 'B=$((0x06511000)); g=$(devmem $B 32); devmem $B 32 $((g & ~0x40000000)); v=$(devmem $((B + 0x7fc)) 32); devmem $B 32 $g; echo $v' </dev/null)"
qa_log "gamma table entry 255: $lut"
check "TCON gamma table holds the 2500 K white (0x00FFA047)" test "$lut" = 0x00FFA047
now="$(remote 'date +%H' </dev/null)"; now=$((10#$now))
in_from="$(printf '%02d:00' "$now")"; in_to="$(printf '%02d:00' $(((now + 2) % 24)))"
out_from="$(printf '%02d:00' $(((now + 3) % 24)))"; out_to="$(printf '%02d:00' $(((now + 5) % 24)))"
check "Scheduled, now inside the window: active" bash -c "dctl night-light-strength 50 >/dev/null && dctl night-light-schedule $in_from $in_to >/dev/null && dctl night-light auto >/dev/null && wstate active 1 && wstate temperature 4500"
check "Scheduled, now outside the window: back to the Color Temperature" bash -c "dctl night-light-schedule $out_from $out_to >/dev/null && wstate active 0 && wstate temperature 5000"
check "bad values refused" bash -c "! dctl temperature 9000 && ! dctl night-light-strength 5 && ! dctl night-light-schedule 25:00 07:00 && ! dctl night-light dim"
restore; trap - EXIT
check "user values restored" test "$(dctl temperature) $(dctl night-light | grep -v '^active=' | tr '\n' ' ')" = "$t0 $(echo "$n0" | grep -v '^active=' | tr '\n' ' ')"
qa_done
