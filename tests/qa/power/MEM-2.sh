# title: Memory and CPU beside a game: Home gives its pictures back, everything that is not the game stays out of its way
# level: nightly
# layer: D
# needs: qa-profile
# timeout: 90
# covers: system:gba
# docs/dev/perf-power.md "Memory and CPU beside a game".
qa_require_idle
game="$(remote 'nuubos-libraryctl games system:gba' | sed -n 's/^game=//p' | head -n1 | cut -f1)"
[ -n "$game" ] || { qa_skip "no GBA game on this console"; qa_done; }
qa_restore 'nuubos-emuctl status | grep -q "^state=running" && nuubos-emuctl quit; true'
remote "nuubos-emuctl game-reset $game" >/dev/null
check "a GBA game starts" test "$(remote "nuubos-emuctl launch $game new")" = OK || qa_done
for _ in $(seq 1 20); do [ "$(remote 'nuubos-emuctl status' | kv state)" = running ] && break; sleep 1; done
sleep 8   # Home's free memory goes back once it is quiet
# name, own memory in KB, CPU ticks: twice, 10 s apart.
sample() { for p in /proc/[0-9]*; do n="$(cat $p/comm 2>/dev/null)"; [ -n "$(tr -d '\0' < $p/cmdline 2>/dev/null)" ] || n="[$n]"; m="$(awk '/^Pss_Anon:|^SwapPss:/{s+=$2} END{print s+0}' $p/smaps_rollup 2>/dev/null)"; t="$(sed 's/.*) //' $p/stat 2>/dev/null | awk '{print $12+$13}')"; [ -n "$t" ] && echo "${p#/proc/} ${m:-0} $t $n"; done; }
remote "$(declare -f sample); sample > /tmp/m2a; sleep 10; sample > /tmp/m2b; awk 'NR==FNR{t[\$1]=\$3;next} (\$1 in t){n=\$4; if (NF>4) n=n "_" \$5; print n, \$2, \$3-t[\$1]}' /tmp/m2a /tmp/m2b; rm -f /tmp/m2a /tmp/m2b; awk '/MemAvailable/{print \"available\", \$2, 0}' /proc/meminfo" \
    | grep -vE '^(sample|sh|sleep|awk|cat|sed|dropbear|sshd)' | sort -k3nr > "$QA_RUN/logs/mem-2.txt"
read -r home cpu services < <(awk '$1=="nuubui-home"{h=$2} $1!="retroarch" && $1 !~ /^\[/ && $1!="available"{c+=$3; if ($1!="nuubui-home" && $1!="syncthing") s+=$2} END{printf "%d %.1f %d\n", h/1024, c/10, s/1024}' "$QA_RUN/logs/mem-2.txt")
qa_log "available: $(awk '$1=="available"{print int($2/1024)}' "$QA_RUN/logs/mem-2.txt") MB; busiest: $(awk '$3>0{printf "%s %.1f%% ", $1, $3/10}' "$QA_RUN/logs/mem-2.txt" | cut -c1-200)"
check "the figures are there" test "$home" -gt 5 -a "$services" -gt 5
check "Home's own memory beside the game: $home MB (at most ${QA_GAME_HOME_MB:-30})" test "$home" -le "${QA_GAME_HOME_MB:-30}"
check "services: $services MB (at most ${QA_SERVICES_MB:-36})" test "$services" -le "${QA_SERVICES_MB:-36}"
check "CPU of all that is not the game: $cpu % of a core (at most ${QA_GAME_CPU:-12})" awk "BEGIN{exit !($cpu <= ${QA_GAME_CPU:-12})}"
# A light game keeps its speed at 1032 MHz, 0.9 V (emud game_cpu_behind): a
# hiccup took the limit away for ever, from every game in the end.
cap="$(remote 'cat /run/nuubos/game-cpu-max 2>/dev/null; cat /sys/devices/system/cpu/cpufreq/policy0/scaling_max_freq' | tr '\n' ' ')"
check "the CPU is held at 1032 MHz (limit, clock: $cap)" test "$cap" = "1032000 1032000 "
remote 'nuubos-emuctl quit' >/dev/null; for _ in $(seq 1 20); do qa_idle && break; sleep 1; done
check "back at Home" qa_idle
qa_done
