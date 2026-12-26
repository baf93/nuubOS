# title: Minimal stack: scrolling Home drawn by the CPU keeps 60 pictures a second, also with the themes that have a Home of their own
# level: rc
# layer: D
# needs: qa-profile uinput-nav
# timeout: 240
# Home is started again with NUUBOS_UI_STATS=1 (one line a second in
# /run/nuubos/ui-direct.log), then again without.
ui_direct || qa_skip "the UI runs on labwc (nuubos-ui-direct on, then restart)"
qa_needs uinput-nav
qa_require_idle
qa_in_qa_profile || { qa_bad "not in the QA profile"; qa_done; }
# Without the diagnostic mode the log is a link to /dev/null.
again() { remote "rm -f /run/nuubos/ui-direct.log; { /etc/init.d/S50nuubos-ui stop; $1 /etc/init.d/S50nuubos-ui start; } </dev/null >/dev/null 2>&1"; for _ in $(seq 1 40); do remote '[ -e /run/nuubos/ui-ready ]' && return 0; sleep 1; done; return 1; }
qa_restore '{ /etc/init.d/S50nuubos-ui stop; /etc/init.d/S50nuubos-ui start; } </dev/null >/dev/null 2>&1; true'
qa_touched "Home restarted twice"
check "Home with its numbers on" again NUUBOS_UI_STATS=1 || qa_done
ui_wait_ctx home 10; sleep 4
qa_restore 'pkill -f "uinput-nav [@]"; pkill -f "sleep 10000[0]"; rm -f /tmp/qa-nav; true'
ui_pad_start
# scroll NAME: the middle one of the seconds in which it moved, their mean time
# a picture, the slowest one, the pictures that came later than a refresh after
# the one before while something moved, the longest work between two pictures.
scroll() {
    # Down to Systems: a long row, it moves at every step (Recently Played may
    # be a few cards that stand still).
    ui_press D; sleep 1
    n0="$(remote 'wc -l < /run/nuubos/ui-direct.log')"
    ui_press "$(printf "R%.0s" $(seq 30))$(printf "L%.0s" $(seq 30))" 100
    remote "tail -n +$((n0 + 1)) /run/nuubos/ui-direct.log" > "$QA_RUN/logs/min-4-$1.txt"
    read -r secs fps draw worst late logic < <(sed -n 's/.* frames \([0-9]*\) in \([0-9.]*\)s draw \([0-9.]*\) ms copy \([0-9.]*\) ms worst \([0-9.]*\) ms area [0-9]*% late \([0-9]*\) logic \([0-9.]*\) ms.*/\1 \2 \3 \4 \5 \6 \7/p' "$QA_RUN/logs/min-4-$1.txt" \
        | awk '$2 < 1.2 && $1 > 20 {print $1/$2, $3+$4, $5, $6, $7}' | sort -n | awk '{f[++n]=$1; d+=$2; if ($3>w) w=$3; l+=$4; if ($5>g) g=$5} END{printf "%d %d %.1f %.1f %d %.1f\n", n, f[int((n+1)/2)]+0.5, n ? d/n : 0, w, l, g}')
    qa_log "$1: $secs seconds of scrolling: $fps pictures a second, $draw ms each, the slowest $worst, $late late, at most $logic ms of other work before one"
    check "$1: enough seconds measured ($secs)" test "$secs" -ge 2
    # "60 fps fissi" (the user, 2026-12-25): every refresh has its picture.
    check "$1: $fps pictures a second (59 or more)" test "$fps" -ge 59
    check "$1: $late pictures late (at most ${QA_LATE_MAX:-2})" test "$late" -le "${QA_LATE_MAX:-2}"
}
scroll nuubos
# Themes with a Home of their own (terminal has nothing that moves).
for t in gazette lounge kapow; do ui_theme "$t"; sleep 2; scroll "$t"; done
ui_pad_stop
qa_done
