# title: Find a Game: a result opens with its cover and title, also one that is not on Home (QA profile)
# level: nightly
# layer: D
# timeout: 120
# needs: qa-profile uinput-nav
# User, 2026-12-31 (RG35XX Pro on rc.1): the empty cover of UI-16 also after a
# search. Same screen, another way in: the results are no cards of Home.
qa_needs uinput-nav
qa_require_idle
qa_in_qa_profile || { qa_bad "not in the QA profile"; qa_done; }
for _ in $(seq 1 10); do [ "$(ui_ctx)" = home ] && break; sleep 1; done
[ "$(ui_ctx)" = home ] || qa_skip "Home is not on screen (context $(ui_ctx))"
users="/userdata/users/$(qa_profile_id)"
# The keyboard opens on Q: the first result of "q" with a cover, a light
# system, not among the recent ones and without states here.
pick="$(remote_sh <<EOT
nuubos-libraryctl status | sed -n 's/^recent=\([^	]*\).*/\1/p' > /tmp/qa-recent
nuubos-libraryctl search q=q | sed -n 's/^game=//p' | awk -F'\t' '{print NR - 1 "\t" \$1 "\t" (\$4 != "" && \$8 == 1)}' | head -n 30 | while IFS='	' read -r at id ok; do
    [ "\$ok" = 1 ] || continue
    grep -qxF "\$id" /tmp/qa-recent && continue
    f="\$(nuubos-libraryctl details \$id | sed -n 's/^file=//p')"; n="\${f##*/}"; n="\${n%.*}"
    case "\$f" in */nes/*|*/snes/*|*/gb/*|*/gbc/*|*/gba/*|*/megadrive/*|*/mastersystem/*|*/gamegear/*) ;; *) continue ;; esac
    [ -f "\$f" ] && [ -z "\$(find $users/states -type f 2>/dev/null | grep -F "/\$n.")" ] && { printf '%s\t%s\t%s\n' "\$at" "\$id" "\$n"; break; }
done
rm -f /tmp/qa-recent
EOT
)"
IFS='	' read -r at id name <<<"$pick"
[ -n "$id" ] || qa_skip "no light game with a cover beyond the recent ones among the results of q"
qa_log "result $at: $name"
qa_restore 'pkill -f "uinput-nav [@]"; pkill -f "sleep 10000[0]"; rm -f /tmp/qa-nav; true'
qa_restore 'nuubos-emuctl status | grep -q "^state=running" && nuubos-emuctl quit; true'
ui_pad_start
sleep 2
ui_press E; sleep 1
ui_press A; sleep 0.5
ui_press A; ui_press S; sleep 2
ui_press DD 300
[ "$at" -gt 0 ] && ui_press "$(printf 'R%.0s' $(seq 1 "$at"))" 250
sleep 1; ui_shot found
remote "echo 'A 50' > /tmp/qa-nav"; sleep 0.8; ui_shot opening
# The cover's place: many colours, not one flat rectangle.
n="$(python3 - "$QA_RUN/shots/opening.ppm" <<'PY'
import sys
d = open(sys.argv[1], 'rb').read().split(b'\n', 3); w, h = map(int, d[1].split()); p = d[3]
print(len({p[(y * w + x) * 3:(y * w + x) * 3 + 3] for y in range(int(h * .22), int(h * .5), 2) for x in range(int(w * .42), int(w * .58), 2)}))
PY
)"
check "the opening screen has the cover ($n colours)" test "$n" -gt 200
for _ in $(seq 1 10); do [ "$(remote 'nuubos-emuctl status' | kv state)" = running ] && break; sleep 1; done
check "it is the chosen result" test "$(remote 'nuubos-emuctl status' | kv game)" = "$id"
remote 'nuubos-emuctl quit' >/dev/null
for _ in $(seq 1 15); do qa_idle && break; sleep 1; done
# What the quit saved: this game had no states here before.
printf '%s' "$name" | remote "read -r n; [ -n \"\$n\" ] && find $users/states -type f | grep -F \"/\$n.\" | while read -r f; do rm -f \"\$f\"; done"
check "idle again" qa_idle
ui_press BB 400
ui_pad_stop
qa_done
