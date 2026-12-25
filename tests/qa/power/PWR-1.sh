# title: Product Sleep and RTC wake x3: the console really sleeps, comes back with services, Wi-Fi and a clean kernel log
# level: rc
# layer: D
# needs: sleep-ok
# timeout: 420
# covers: daemon:systemd:ACTION
qa_needs sleep-ok
qa_require_idle
ui_direct && QA_PROCS="$(tr " " "\n" <<<"$QA_PROCS" | grep -vxE "labwc|nuubos-quick-me")"
# HyperSleep wakes only with the power button: off for the test, back after.
hs="$(remote 'nuubos-systemctl status' | kv hypersleep)"
if [ "$hs" = 1 ]; then
    remote 'nuubos-systemctl set-hypersleep 0' >/dev/null
    qa_restore 'nuubos-systemctl set-hypersleep 1'
    qa_touched "HyperSleep turned off for the RTC-wake sleep test, on again after"
fi
# At brightness 1 the panel stayed black after a wake (GitHub #37).
br="$(remote 'nuubos-displayctl brightness' | grep -oE '[0-9]+' | head -n1)"
if [ -n "$br" ]; then
    remote 'nuubos-displayctl brightness 1' >/dev/null
    qa_restore "nuubos-displayctl brightness $br"
    light="$(remote 'cat /sys/class/backlight/*/actual_brightness /sys/class/backlight/*/bl_power' | tr '\n' ' ')"
fi
for n in 1 2 3; do
    before="$(remote 'dmesg | tail -n 1 | sed "s/^\[ *//; s/\].*//"; cat /sys/power/suspend_stats/success 2>/dev/null || grep -c "PM: suspend exit" /dev/null')"
    # The time of the last line, not the number of lines: a full log stays as long.
    last="$(head -n1 <<<"$before")"; okb="$(sed -n 2p <<<"$before")"
    remote 'echo 0 > /sys/class/rtc/rtc1/wakealarm; echo +20 > /sys/class/rtc/rtc1/wakealarm; (sleep 1; nuubos-systemctl sleep) >/dev/null 2>&1 &' </dev/null
    asleep=0
    for _ in $(seq 1 20); do sleep 1; timeout 3 "${NUUBOS_QA_SSH:-ssh}" -o ConnectTimeout=2 -o ControlPath=none "$QA_TARGET" true 2>/dev/null || { asleep=1; break; }; done
    back=0
    for _ in $(seq 1 30); do remote true 2>/dev/null && { back=1; break; }; sleep 2; done
    check "cycle $n: console unreachable while asleep" test "$asleep" = 1
    check "cycle $n: back after the RTC alarm" test "$back" = 1
    [ "$back" = 1 ] || { qa_bad "console did not wake: press the power button"; qa_done; }
    oka="$(remote 'cat /sys/power/suspend_stats/success 2>/dev/null')"
    check "cycle $n: kernel counted one more suspend ($okb -> $oka)" test "${oka:-0}" -gt "${okb:-0}"
    for _ in $(seq 1 20); do remote 'iw dev wlan0 link' | grep -q '^Connected' && break; sleep 1; done
    check "cycle $n: Wi-Fi reconnected" bash -c "remote 'iw dev wlan0 link' | grep -q '^Connected'"
    procs="$(remote 'ps -o comm=' | sort -u)"
    missing=""; for p in $QA_PROCS; do grep -qx "$p" <<<"$procs" || missing="$missing $p"; done
    check "cycle $n: every service still running${missing:+ (missing:$missing)}" test -z "$missing"
    log="$(remote dmesg | sed 's/^\[ *//; s/\]//' | awk -v t="$last" '$1 > t+0')"
    check "cycle $n: the sleep is in the kernel log" grep -q 'PM: suspend entry' <<<"$log"
    bad="$(grep -E 'Oops|BUG:|WARNING:|Call trace|panfrost.*(fault|timeout)|sun50i-iommu.*Page fault|rtw88.*(failed|error|timeout)|mmc[0-9]+:.*(error|timeout)' <<<"$log")"
    check "cycle $n: kernel log clean across sleep" test -z "$bad"
    [ -n "$bad" ] && qa_log "$(head -3 <<<"$bad")"
    # Every program stands still until the last device is back (platform.md
    # "Waking up"): 1300 ms before 2026-12-25, a device waiting there shows.
    wake="$(awk '/Enabling non-boot CPUs/ {a=$1} /PM: suspend exit/ && a {printf "%d", ($1-a)*1000}' <<<"$log")"
    check "cycle $n: the programs run again after ${wake:-?} ms (at most ${QA_WAKE_MS:-450})" test "${wake:-9999}" -le "${QA_WAKE_MS:-450}"
    check "cycle $n: idle (no game started by the wake)" qa_idle
    [ -z "$br" ] || { now="$(remote 'cat /sys/class/backlight/*/actual_brightness /sys/class/backlight/*/bl_power' | tr '\n' ' ')"
        check "cycle $n: the backlight at 1 is as before the sleep ($light-> $now)" test "$now" = "$light"; }
    # audiod recovers a playback PCM that stopped (audio.md "Stalled
    # playback"): it must never be needed across a sleep.
    stalls="$(remote 'cat /run/nuubos/audio-stalls 2>/dev/null | wc -l')"
    check "cycle $n: no stalled audio recovered (${stalls:-0} since boot)" test "${stalls:-0}" = 0
done
qa_done
