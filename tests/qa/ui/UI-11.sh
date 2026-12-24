# title: TV Signal 480i/576i on HDMI (kernel 0120 + wlroots 0004 + nuubos-wl-output-apply): setting, modeset, back to Auto, user value restored
# level: nightly
# layer: D
# timeout: 120
# Device-global setting: the user's value is read first and put back. The
# modeset checks need an HDMI sink that offers 720x480i/720x576i in its EDID.
dctl() { remote "nuubos-displayctl $*" </dev/null; }
crtc_mode() {
    remote 'mount | grep -q debugfs || mount -t debugfs none /sys/kernel/debug; grep -A12 "crtc\[" /sys/kernel/debug/dri/0/state | sed -n "s/.*mode: \"\([^\"]*\)\".*/\1/p" | grep . | head -n 1' </dev/null
}
wmode() { for _ in $(seq 1 10); do [ "$(crtc_mode)" = "$1" ] && return 0; sleep 1; done; return 1; }
export -f dctl crtc_mode wmode
s0="$(dctl tv-signal)"
m0="$(echo "$s0" | kv mode)"
qa_log "user value: $m0; $(echo "$s0" | tr '\n' ' ')"
check "status has mode, connected, 480i, 576i" bash -c "test -n \"$(echo "$s0" | kv mode)\" && test -n \"$(echo "$s0" | kv connected)\" && test -n \"$(echo "$s0" | kv 480i)\" && test -n \"$(echo "$s0" | kv 576i)\""
restore() { dctl tv-signal "$m0" >/dev/null; }
trap restore EXIT
check "bad value refused" bash -c "! dctl tv-signal 1080i && ! dctl tv-signal 480p"
if [ "$(echo "$s0" | kv connected)" != 1 ] || [ "$(echo "$s0" | kv 480i)" != 1 ]; then
    check "saved without HDMI" bash -c "dctl tv-signal 480i && test \"\$(dctl tv-signal | kv mode)\" = 480i"
    restore; trap - EXIT
    check "user value restored" test "$(dctl tv-signal | kv mode)" = "$m0"
    qa_skip "no HDMI sink offering 480i: modeset not checked"
fi
dctl tv-signal auto >/dev/null
auto_mode="$(crtc_mode)"
qa_log "Auto: $auto_mode"
check "Auto is a progressive mode" bash -c "test -n '$auto_mode' && ! echo '$auto_mode' | grep -q 'i\$'"
check "480i: the CRTC runs 720x480i" bash -c "dctl tv-signal 480i && wmode 720x480i"
check "480i: the compositor keeps running" ui_compositor
if [ "$(echo "$s0" | kv 576i)" = 1 ]; then
    check "576i: the CRTC runs 720x576i" bash -c "dctl tv-signal 576i && wmode 720x576i"
fi
check "Auto: back to $auto_mode" bash -c "dctl tv-signal auto && wmode '$auto_mode'"
restore; trap - EXIT
check "user value restored" test "$(dctl tv-signal | kv mode)" = "$m0"
qa_done
