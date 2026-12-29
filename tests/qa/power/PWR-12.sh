# title: After a sleep the speaker is still parked, the light is on and the power LED is lit
# level: nightly
# layer: D
# needs: sleep-ok
# timeout: 90
# User, CubeXX, 2026-12-29: a pop, a green flash and a blink of the LED at the
# wake. The kernel's headphone check after the sleep switched the amplifier on
# by itself. nuubos-suspend is run without the lifecycle hooks: nobody else may
# touch the speaker. HyperSleep itself needs a finger on the power button.
qa_needs sleep-ok
qa_require_idle
qa_restore 'nuubos-audioctl lifecycle resume >/dev/null'
light='cat /sys/class/backlight/*/bl_power /sys/class/backlight/*/actual_brightness | tr "\n" " "'
before="$(remote "$light")"
remote 'nuubos-audioctl lifecycle park' >/dev/null
speaker() { remote 'amixer -c Codec cget name="Speaker Switch"' | sed -n 's/^ *: values=//p'; }
check "the speaker is parked before the sleep" test "$(speaker)" = off
ok="$(remote 'cat /sys/power/suspend_stats/success')"
remote 'echo 0 > /sys/class/rtc/rtc1/wakealarm; echo +8 > /sys/class/rtc/rtc1/wakealarm; (sleep 1; nuubos-suspend quick) >/dev/null 2>&1 &' </dev/null
sleep 12
for _ in $(seq 1 15); do now="$(remote 'cat /sys/power/suspend_stats/success' 2>/dev/null)"; [ "${now:-0}" -gt "${ok:-0}" ] && break; sleep 2; done
check "the console slept and came back ($ok -> ${now:-?})" test "${now:-0}" -gt "${ok:-0}"
sleep 1
check "the speaker is still parked after it" test "$(speaker)" = off
after="$(remote "$light")"
check "the light is as before ($before-> $after)" test "$after" = "$before"
led="$(remote 'cat /sys/module/rg35xx_pro_haptics/parameters/sleep_blink; echo $(( $(devmem 0x0300b124) >> 16 & 15 )) $(( $(devmem 0x0300b130) >> 12 & 1 ))' | tr '\n' ' ')"
check "the LED's pin is an output and high ($led)" test "$led" = "Y 1 1 "
# The amplifier (PI5) goes on while the codec runs, silence is enough: open but
# standing still it pops. As the wake does it, twice: the second time the
# player of the system sounds is there already.
for n in 1 2; do
    remote 'nuubos-audioctl lifecycle park' >/dev/null
    pcm="$(remote 'amp() { [ $(( $(devmem 0x0300b130) >> 5 & 1 )) = 1 ]; }; run() { head -n 1 /proc/asound/card0/pcm0p/sub0/status; }
        sleep 1; amp && echo "on while parked"; /usr/lib/nuubos/lifecycle-hooks/post-wake.d/40-audio-resume; i=0
        while ! amp && [ $i -lt 400 ]; do usleep 10000; i=$((i + 1)); done; run; usleep 300000; run' | tr '\n' ' ')"
    check "wake $n: the codec runs when the amplifier comes on, and after ($pcm)" test "$pcm" = "state: RUNNING state: RUNNING "
    sleep 3
done
check "the speaker is back when the wake is over" test "$(speaker)" = on
qa_done
