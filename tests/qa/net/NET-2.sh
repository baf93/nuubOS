# title: Wi-Fi throughput host <-> console (SSH, 64 MiB each way), no SDIO errors
# level: rc
# layer: D
# timeout: 240
qa_needs wifi
before="$(remote 'dmesg | wc -l')"
s=$(date +%s.%N)
head -c 67108864 /dev/zero | remote 'cat > /dev/null'
up=$(python3 -c "print(round(64/($(date +%s.%N)-$s),1))")
s=$(date +%s.%N)
remote 'head -c 67108864 /dev/zero' > /dev/null
down=$(python3 -c "print(round(64/($(date +%s.%N)-$s),1))")
qa_log "to console ${up} MiB/s, from console ${down} MiB/s (includes SSH crypto)"
check "to console >= ${QA_NET_MIN_MIBS:-2} MiB/s" python3 -c "import sys; sys.exit(0 if $up >= ${QA_NET_MIN_MIBS:-2} else 1)"
check "from console >= ${QA_NET_MIN_MIBS:-2} MiB/s" python3 -c "import sys; sys.exit(0 if $down >= ${QA_NET_MIN_MIBS:-2} else 1)"
errs="$(remote "dmesg | tail -n +$((before+1))" | grep -E 'rtw88|mmc1' | grep -iE 'error|fail|timeout')"
check "no rtw88/SDIO errors during the transfer" test -z "$errs"
qa_done
