# title: Game Details shows a new cover when it comes, without leaving the page (QA profile)
# level: nightly
# layer: D
# timeout: 120
# needs: qa-profile drm-grab uinput-nav
# User, 2027-01-01: after Get Metadata the texts were new, the cover came only
# when one left the page and came back: the page looked before the library had
# read its files again. The cover's file goes away for a moment and comes back
# with the page open, as the download leaves it (file, then a scan).
qa_needs drm-grab uinput-nav
qa_require_idle
qa_in_qa_profile || { qa_bad "not in the QA profile"; qa_done; }
pick="$(remote 'nuubos-libraryctl search' | grep -v "'" | awk -F'\t' '$4 ~ /^\/userdata\/library\/covers\// {print substr($1, 6) "\t" $4}' | head -n 40 \
    | remote 'while IFS="$(printf "\t")" read -r g c; do [ -f "$c" ] && printf "%s\t%s\n" "$g" "$c"; done' | head -n 1)"
game="${pick%%	*}"; cover="${pick#*	}"
[ -n "$game" ] || { qa_skip "no game with a cover"; qa_done; }
away="$cover.qa-ui18"
qa_touched "cover of $game ($cover) renamed for a moment"
qa_restore "[ -f '$away' ] && mv '$away' '$cover' && nuubos-libraryctl scan >/dev/null; true"
qa_restore 'pkill -f "uinput-nav [@]"; pkill -f "sleep 10000[0]"; rm -f /tmp/qa-nav; true'
scan() { # a scan from its start to its end
    remote 'nuubos-libraryctl scan >/dev/null; i=0; while nuubos-libraryctl status | grep -qx scanning=1 && [ $i -lt 60 ]; do sleep 0.3; i=$((i+1)); done'
}
has_cover() { remote "nuubos-libraryctl details $game" | grep -qF "$cover"; }
no_cover() { ! has_cover; }
for _ in $(seq 1 10); do [ "$(ui_ctx)" = home ] && break; sleep 1; done
# The game is the first of Recently Played, without its cover.
remote "nuubos-libraryctl session-begin $game >/dev/null; nuubos-libraryctl session-end $game >/dev/null; mv '$cover' '$away'"
scan
check "the library has no cover for it" no_cover
# Rows that do not go round: "left" ends on the first card.
wrap0="$(remote 'nuubos-libraryctl status' </dev/null | kv wrap_rows)"
qa_restore "nuubos-libraryctl wrap-rows ${wrap0:-1} >/dev/null; true"
remote 'nuubos-libraryctl wrap-rows 0' >/dev/null
ui_pad_start; ui_press UUU 300; ui_press LLLLLLLLLL 200; sleep 1
ui_press N
check "Game Details opens" ui_wait_ctx settings 5 || { ui_pad_stop; qa_done; }
sleep 3; ui_shot bare
remote "mv '$away' '$cover'"; scan
check "the library has the cover" has_cover
sleep 3; ui_shot came
n="$(ui_shot_region bare came 0.03 0.15 0.35 0.55)"
check "the cover came with the page open ($n pixels)" test "$n" -gt 5000
ui_press B; ui_wait_ctx home 5; ui_press N; ui_wait_ctx settings 5; sleep 3; ui_shot again
n="$(ui_shot_region came again 0.03 0.15 0.35 0.55)"
check "the same as leaving and coming back ($n pixels differ)" test "$n" -lt 300
ui_press B; ui_wait_ctx home 5
ui_pad_stop
qa_done
