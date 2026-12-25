# title: Home shows a game's new cover after a library change, without a restart (same file path, new picture)
# level: nightly
# layer: D
# timeout: 120
# needs: qa-profile drm-grab uinput-nav
# covers: daemon:libraryd:SESSION_BEGIN daemon:libraryd:SESSION_END daemon:libraryd:PLAYED
# A re-scrape or an Advanced Search writes the new cover over the old path:
# Home's decoded-cover cache (keyed by path) kept the old picture until a
# restart (Discord 2026-12-10). Two games whose cover file is there (the
# library may still name one that is gone). The game goes on the QA profile's Recently
# Played, its cover file is replaced by another game's, a library change
# follows; the original file comes back with its own mtime afterwards.
qa_needs drm-grab uinput-nav
qa_require_idle
qa_in_qa_profile || { qa_bad "not in the QA profile"; qa_done; }
pick="$(remote 'nuubos-libraryctl search' | grep -v "'" | awk -F'\t' '$4 ~ /^\/userdata\/library\/covers\// {print substr($1, 6) "\t" $4}' | head -n 40 \
    | remote 'while IFS="$(printf "\t")" read -r g c; do [ -f "$c" ] && printf "%s\t%s\n" "$g" "$c"; done' | head -n 2)"
game="$(sed -n 1p <<<"$pick" | cut -f1)"; cover="$(sed -n 1p <<<"$pick" | cut -f2)"; other="$(sed -n 2p <<<"$pick" | cut -f2)"
[ -n "$game" ] && [ -n "$other" ] || { qa_skip "fewer than two games with a cover"; qa_done; }
backup=/userdata/.qa-ui4-cover.png
qa_touched "cover of $game ($cover) replaced for a moment, restored with its mtime"
remote "cp -p '$cover' '$backup'"
qa_restore "[ -f '$backup' ] && cp -p '$backup' '$cover' && rm -f '$backup'; nuubos-libraryctl played $game 1 >/dev/null; true"
remote "nuubos-libraryctl session-begin $game >/dev/null; nuubos-libraryctl session-end $game >/dev/null"
for _ in $(seq 1 10); do [ "$(ui_ctx)" = home ] && break; sleep 1; done
sleep 3
# The game is the first of Recently Played: that row in view (an
# earlier test may have left the focus on another row).
qa_restore 'pkill -f "uinput-nav [@]"; pkill -f "sleep 10000[0]"; rm -f /tmp/qa-nav; true'
ui_pad_start; ui_press UUU 300; ui_pad_stop; sleep 4
ui_shot c0; r="$(ui_shot_check c0)"; check "Home with the game in Recently Played: $r" test $? = 0
remote "cp '$other' '$cover' && nuubos-libraryctl played $game 1 >/dev/null"
r="$(ui_shot_until c1 10 ui_shot_check c1 c0)"; check "new picture at the same path shown after the change: $r" test $? = 0
remote "cp -p '$backup' '$cover' && rm -f '$backup' && nuubos-libraryctl played $game 1 >/dev/null"
r="$(ui_shot_until c2 10 ui_shot_check c2 c1)"; check "original cover back: $r" test $? = 0
qa_done
