# title: Buttons of every system: what each core does with each button is the approved table, and the Controls page names it right
# level: rc
# layer: D
# needs: qa-profile fixtures
# timeout: 1500
# The way from the console's buttons to RetroArch's pad is one for every
# system (inputd's game pad and its autoconfig: EMU-11 presses them all);
# from there each core decides, and says so in RetroArch's debug log.
qa_require_idle
qa_in_qa_profile || { qa_bad "not in the QA profile"; qa_done; }
active=/run/nuubos/diagnostics/active
remote "[ ! -e $active ]" || qa_skip "diagnostic mode is on"
cfg="/userdata/users/$(qa_profile_id)/appdata/retroarch/retroarch.cfg"
level() { remote "sed -i 's/^\(frontend\|libretro\)_log_level = .*/\1_log_level = \"$1\"/' $cfg"; }
cores="$(remote 'ls /usr/lib/libretro/' | sed -n 's/_libretro\.so$//p')"
while IFS='|' read -r sys list _ <&3; do
    case "$sys" in ''|'#'*) continue ;; esac
    [ -n "${QA_PAD_SYSTEMS:-}" ] && case " $QA_PAD_SYSTEMS " in *" $sys "*) ;; *) continue ;; esac
    game="$(qa_fixture_games "$sys" | head -n1 | cut -f1)"
    [ -n "$game" ] || game="$(remote "nuubos-libraryctl games system:$sys" | sed -n 's/^game=//p' | head -n1 | cut -f1)"
    if [ -z "$game" ] || qa_bios_missing "$sys"; then untested="${untested:-} $sys"; continue; fi
    for core in $(tr ',' ' ' <<<"$list"); do
        grep -qx "$core" <<<"$cores" && echo "$sys $core $game"
    done
done 3< "$REPO/package/nuubos/nuubos-emulation/src/cores.conf" > "$QA_RUN/pads.list"
qa_restore "rm -f $active; rm -rf /tmp/qa-pads /tmp/pad-map.sh; sed -i 's/^\(frontend\|libretro\)_log_level = .*/\1_log_level = \"1\"/' $cfg"
level 0
remote "mkdir -p /run/nuubos/diagnostics; touch $active; cat > /tmp/pad-map.sh" < "$REPO/tests/qa/device/pad-map.sh"
qa_log "$(wc -l < "$QA_RUN/pads.list") systems and cores to read"
remote 'sh /tmp/pad-map.sh' < "$QA_RUN/pads.list"
mkdir -p "$QA_RUN/pads"
remote 'cd /tmp/qa-pads && tar cf - .' | tar xf - -C "$QA_RUN/pads"
remote "rm -f $active"; level 1
check "a log from every core" test "$(ls "$QA_RUN/pads" | wc -l)" = "$(wc -l < "$QA_RUN/pads.list")"
python3 "$REPO/tests/qa/emu/pad_map.py" "$QA_RUN/pads" "$REPO/package/nuubos/nuubos-emulation/src/emud.c" \
    "$REPO/tests/qa/expect/pad-map.txt" "$QA_RUN/pad-map.txt"
check "the buttons are the approved ones" test $? = 0
[ -n "${untested:-}" ] && qa_log "no game or BIOS on this console for:$untested"
qa_done
