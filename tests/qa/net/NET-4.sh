# title: Wi-Fi on USB: every driver loads, and a radio that goes and comes back is connected again
# level: nightly
# layer: D
# timeout: 100
# Reddit, 2026-12-29 (RG28XX with a USB adapter). No adapter needed: the
# built-in radio's driver is taken away for eight seconds and put back, what an
# adapter pulled out and plugged in looks like to the services.
qa_require_idle
bad="$(remote 'for m in $(sed -n "s/^blacklist //p" /usr/lib/nuubos/no-*-dongles.conf); do modprobe $m 2>&1 || echo "$m: not loaded"; lsmod | grep -q "^$m " || echo "$m: not there"; done; for m in $(sed -n "s/^blacklist //p" /usr/lib/nuubos/no-*-dongles.conf); do modprobe -r $m 2>/dev/null; done; dmesg | grep -E "Unknown symbol|disagrees about" | tail -n 3')"
check "every USB radio driver loads${bad:+ ($bad)}" test -z "$bad"
[ "$(remote 'sed -n s/^wifi=//p /run/nuubos/capabilities')" = 1 ] || { qa_log "no radio of its own here"; qa_done; }
check "a radio of its own keeps the USB drivers out" remote 'test -e /run/modprobe.d/no-wifi-dongles.conf'
remote 'iw dev wlan0 link' | grep -q '^Connected' || qa_skip "Wi-Fi is not connected"
remote 'rm -f /tmp/qa-radio; (sleep 1; rmmod rtw88_8821cs; sleep 4; { ls -d /sys/class/net/wlan0; pidof wpa_supplicant; sed -n s/^WIFI_STATE=//p /run/nuubos/statusd.state; } >/tmp/qa-radio 2>/dev/null; sleep 4; modprobe rtw88_8821cs) >/dev/null 2>&1 &' </dev/null
qa_restore 'rm -f /tmp/qa-radio; [ -e /sys/class/net/wlan0 ] || modprobe rtw88_8821cs'
sleep 14
back=0
for _ in $(seq 1 15); do timeout 5 "${NUUBOS_QA_SSH:-ssh}" -o ConnectTimeout=3 -o ControlPath=none "$QA_TARGET" true 2>/dev/null && { back=1; break; }; sleep 2; done
check "connected again by itself" test "$back" = 1
[ "$back" = 1 ] || { qa_bad "Wi-Fi did not come back: restart the console"; qa_done; }
check "without the radio: no wpa_supplicant, and the top bar says off" test "$(remote 'cat /tmp/qa-radio' | tr '\n' ' ')" = "off "
check "one wpa_supplicant now" test "$(remote 'pidof wpa_supplicant' | wc -w)" = 1
check "statusd's listener is back" bash -c "remote 'ps' | grep -q '[w]pa_cli -B -i wlan0'"
qa_done
