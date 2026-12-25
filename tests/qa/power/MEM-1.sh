# title: Memory and CPU of the services at Home: no 2 MB pages outside games, memory budget, the library scan is cheap
# level: nightly
# layer: D
# timeout: 90
# docs/dev/perf-power.md "Memory at rest". 2 MB pages gave every service 2 MB
# for a few hundred KB, 70 MB in all; the scan of the library kept a core busy
# for 55 s after every start (2026-12-25).
qa_require_idle
huge="$(remote 'for p in /proc/[0-9]*; do awk -v n="$(cat $p/comm 2>/dev/null)" "/^AnonHugePages:/{if(\$2)printf \"%s:%d \", n, \$2}" $p/smaps_rollup 2>/dev/null; done')"
check "no service has 2 MB pages${huge:+ ($huge)}" test -z "$huge"
check "games may have them" remote 'grep -q "\[always\]" /sys/kernel/mm/transparent_hugepage/enabled'
own="$(remote 'for p in /proc/[0-9]*; do n="$(cat $p/comm 2>/dev/null)"; case "$n" in nuubui-home|syncthing|"") continue;; esac; awk "/^Pss_Anon:|^SwapPss:/{s+=\$2} END{print s+0}" $p/smaps_rollup 2>/dev/null; done' | awk '{s+=$1} END{print int(s/1024)}')"
check "own memory of all services but Home and Syncthing: $own MB (at most ${QA_SERVICES_MB:-36})" test "$own" -le "${QA_SERVICES_MB:-36}"
scan="$(remote 'L=$(pidof nuubos-libraryd); a=$(awk "{print \$14+\$15}" /proc/$L/stat); nuubos-libraryctl scan >/dev/null; sleep 1; i=0
    while [ $(ls /proc/$L/task | wc -l) -gt 1 ] && [ $i -lt 40 ]; do sleep 1; i=$((i+1)); done; echo $(($(awk "{print \$14+\$15}" /proc/$L/stat)-a)) $(grep -vc "^#" /userdata/library/catalog.tsv)')"
read -r ticks games <<<"$scan"
check "a library scan of $games games: $((ticks * 10)) ms of CPU (at most 1 s + 1 ms a game)" test $((ticks * 10)) -le $((1000 + games))
qa_done
