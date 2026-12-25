# title: Volume key held: the volume stops with the key, not a second after
# level: nightly
# layer: D
# needs: evdev-press
# timeout: 60
# Every repeat of a held key was drawn one by one: the volume went on for ~1 s
# after the release (user, 2026-12-24).
qa_needs evdev-press
qa_require_idle
vol() { remote 'nuubos-audioctl status' | sed -n 's/^volume.speaker=//p'; }
[ "$(remote 'nuubos-audioctl status' | sed -n 's/^selected=//p')" = speaker ] || qa_skip "the sound is not on the speaker"
v0="$(vol)"
qa_restore "nuubos-audioctl volume $v0 >/dev/null; true"
key=115; [ "$v0" -gt 50 ] && key=114
got="$(remote "/tmp/evdev-press gpio-keys-volume $key 1500 >/dev/null 2>&1; a=\$(nuubos-audioctl status | sed -n 's/^volume.speaker=//p'); sleep 0.25; b=\$(nuubos-audioctl status | sed -n 's/^volume.speaker=//p'); sleep 1.5; c=\$(nuubos-audioctl status | sed -n 's/^volume.speaker=//p'); echo \$a \$b \$c")"
read -r a b c <<<"$got"
check "the held key moves the volume ($v0 -> $a)" test "$a" != "$v0"
check "0.25 s after the release it stands still ($b, then $c)" test "$b" = "$c"
qa_done
