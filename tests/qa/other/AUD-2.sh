# title: Audio reset to defaults, then every user value put back exactly (status, sound toggles and nuubos.conf identical)
# level: rc
# layer: D
# needs: qa-sock
# timeout: 120
# covers: daemon:audiod:RESET
qa_needs qa-sock
qa_require_idle
st0="$(remote 'nuubos-audioctl status')"
conf0="$(remote 'grep "^AUDIO_" /state/config/nuubos.conf | sort')"
nav="$(qsock audiod 'SYSTEM NAVIGATION GET' | tr -d '\r\n')"; ntf="$(qsock audiod 'SYSTEM NOTIFY GET' | tr -d '\r\n')"
check "sound toggles readable (navigation $nav, notify $ntf)" test -n "$nav" -a -n "$ntf"
mode="$(kv mode <<<"$st0" | tr 'A-Z' 'a-z')"
restore="nuubos-audioctl output $mode"
for dev in speaker headphones bluetooth usb; do restore="$restore; nuubos-audioctl volume $dev $(kv volume.$dev <<<"$st0")"; done
restore="$restore; nuubos-audioctl system-volume $(kv volume.system <<<"$st0"); nuubos-audioctl home-music-volume $(kv volume.home_music <<<"$st0")"
restore="$restore; /tmp/qa-sock audiod 'APPLICATIONS VOLUME SET $(kv volume.applications <<<"$st0")'"
restore="$restore; /tmp/qa-sock audiod 'SYSTEM NAVIGATION SET $nav'; /tmp/qa-sock audiod 'SYSTEM NOTIFY SET $ntf'"
qa_restore "$restore"
qa_touched "audio reset to defaults for a few seconds, every value put back"
check "reset-defaults" bash -c "remote 'nuubos-audioctl reset-defaults' | grep -q '^OK'"
st1="$(remote 'nuubos-audioctl status')"
qa_log "after reset: speaker $(kv volume.speaker <<<"$st1"), system $(kv volume.system <<<"$st1"), applications $(kv volume.applications <<<"$st1"), mode $(kv mode <<<"$st1")"
check "output back to auto" test "$(kv mode <<<"$st1")" = auto
check "applications volume back to its default (100)" test "$(kv volume.applications <<<"$st1")" = 100
remote "$restore" >/dev/null
st2="$(remote 'nuubos-audioctl status')"
for k in mode volume.speaker volume.headphones volume.bluetooth volume.usb volume.system volume.applications volume.home_music system.navigation_enabled volume.step; do
    check "$k back ($(kv "$k" <<<"$st0") -> $(kv "$k" <<<"$st2"))" test "$(kv "$k" <<<"$st0")" = "$(kv "$k" <<<"$st2")"
done
check "notification sounds back ($ntf)" test "$(qsock audiod 'SYSTEM NOTIFY GET' | tr -d '\r\n')" = "$ntf"
# A missing sound toggle line means its default (1): the reset writes it out.
norm() { { cat; printf 'AUDIO_SYSTEM_NAVIGATION_ENABLED=1\nAUDIO_SYSTEM_NOTIFY_ENABLED=1\n'; } | grep -v '^AUDIO_SYSTEM_POWER_ENABLED=' | sort -t= -k1,1 -u -s; }
# audiod writes volumes 400 ms after the last change (debounce): poll.
for _ in 1 2 3 4 5 6 7 8 9 10 11 12; do
    conf2="$(remote 'grep "^AUDIO_" /state/config/nuubos.conf | sort')"
    [ "$(norm <<<"$conf0")" = "$(norm <<<"$conf2")" ] && break
    sleep 0.25
done
confdiff="$(diff <(norm <<<"$conf0") <(norm <<<"$conf2") | grep '^[<>]' | tr '\n' ' ')"
[ -n "$confdiff" ] && qa_log "nuubos.conf AUDIO_* before (<) / after (>): $confdiff"
check "AUDIO_* settings of nuubos.conf identical (missing toggle = default 1)" test "$(norm <<<"$conf0")" = "$(norm <<<"$conf2")"
# No start or power off sound since 1.1.0 nightly 5: gone from the image and
# from the socket (a removed option must not come back by a merge).
check "no start, restart or power off sound" remote '! ls /usr/share/nuubos/audio/system | grep -qE "^(boot|restart|poweroff)\.wav$"'
check "no power sound switch" bash -c "! qsock audiod 'SYSTEM POWER GET' | grep -qE '^[01]'"
qa_done
