# title: Netplay: a game joined opens with its cover and title, also one that is not on Home (QA profile, a stand-in host)
# level: nightly
# layer: D
# timeout: 120
# needs: qa-profile uinput-nav netplay-host
# User, 2026-12-29, first game between two consoles: "copertina vuota e titolo
# vuoto". The opening screen took both from the cards on the screen only.
qa_needs uinput-nav netplay-host
qa_require_idle
qa_in_qa_profile || { qa_bad "not in the QA profile"; qa_done; }
for _ in $(seq 1 10); do [ "$(ui_ctx)" = home ] && break; sleep 1; done
[ "$(ui_ctx)" = home ] || qa_skip "Home is not on screen (context $(ui_ctx))"
at="$(remote 'nuubos-libraryctl status' </dev/null | sed -n 's/^app=\([^	]*\).*/\1/p' | grep -nx netplay | cut -d: -f1)"
[ -n "$at" ] || qa_skip "no Netplay application on this Home"
states="/userdata/users/$(qa_profile_id)/states/snes"
# A SNES game with a cover, not among the recent ones, without states here.
game="$(remote_sh <<EOT
nuubos-libraryctl status | sed -n 's/^recent=\([^	]*\).*/\1/p' > /tmp/qa-recent
nuubos-libraryctl games system:snes | sed -n 's/^game=//p' | awk -F'\t' '\$4 != "" && \$8 == 1 {print \$1}' | grep -vxFf /tmp/qa-recent | head -n 40 | while read -r id; do
    f="\$(nuubos-libraryctl details \$id | sed -n 's/^file=//p')"; n="\${f##*/}"
    [ -f "\$f" ] && [ -z "\$(find $states -name "\${n%.*}*" 2>/dev/null | grep -F "\${n%.*}" | head -n1)" ] && { printf '%s\t%s\n' "\$id" "\$n"; break; }
done
rm -f /tmp/qa-recent
EOT
)"
id="${game%%	*}"; file="${game#*	}"
[ -n "$id" ] || qa_skip "no SNES game with a cover beyond the recent ones"
qa_log "hosted: $file"
wrap0="$(remote 'nuubos-libraryctl status' </dev/null | kv wrap_rows)"
qa_restore "nuubos-libraryctl wrap-rows ${wrap0:-1} >/dev/null; true"
qa_restore 'pkill -f "uinput-nav [@]"; pkill -f "sleep 10000[0]"; pkill netplay-host; rm -f /tmp/qa-nav; true'
qa_restore 'nuubos-emuctl status | grep -q "^state=running" && nuubos-emuctl quit; true'
remote 'nuubos-libraryctl wrap-rows 0' >/dev/null
printf '%s' "$file" | remote 'read -r f; (/tmp/netplay-host Snes9x "$f" 60 >/dev/null 2>&1 &)'
ui_pad_start
sleep 2
ui_press DDDDDDDDDDDDDDDDDDDD 150
ui_press LLLLLLLLLLLLLLL 150
[ "$at" -gt 1 ] && ui_press "$(printf 'R%.0s' $(seq 2 "$at"))" 200
ui_press A
check "Netplay opens" ui_wait_ctx netplay 5 || { ui_pad_stop; qa_done; }
sleep 3; ui_shot netplay
remote "echo 'A 50' > /tmp/qa-nav"; sleep 0.5; ui_shot opening
# The cover's place: many colours, not one flat rectangle.
n="$(python3 - "$QA_RUN/shots/opening.ppm" <<'PY'
import sys
d = open(sys.argv[1], 'rb').read().split(b'\n', 3); w, h = map(int, d[1].split()); p = d[3]
print(len({p[(y * w + x) * 3:(y * w + x) * 3 + 3] for y in range(int(h * .22), int(h * .5), 2) for x in range(int(w * .42), int(w * .58), 2)}))
PY
)"
check "the opening screen has the cover ($n colours)" test "$n" -gt 200
for _ in $(seq 1 10); do [ "$(remote 'nuubos-emuctl status' | kv state)" = running ] && break; sleep 1; done
check "it is the hosted game" test "$(remote 'nuubos-emuctl status' | kv game)" = "$id"
remote 'nuubos-emuctl quit' >/dev/null
for _ in $(seq 1 15); do qa_idle && break; sleep 1; done
# What the quit saved: this game had no states here before.
printf '%s' "${file%.*}" | remote "read -r n; find $states -type f | grep -F \"/\$n.\" | while read -r f; do rm -f \"\$f\"; done"
check "idle again" qa_idle
ui_pad_stop
qa_done
