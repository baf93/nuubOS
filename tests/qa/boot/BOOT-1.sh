# title: Clean boot: services running, sockets present, no unclean start
# level: nightly
# layer: D
# timeout: 60
# covers: service:*
ps_list="$(remote 'ps -o comm=' | sort -u)"
ui_direct && QA_PROCS="$(tr " " "\n" <<<"$QA_PROCS" | grep -vxE "labwc|nuubos-quick-me")"
for p in $QA_PROCS; do
    check "process $p" grep -qx "$p" <<<"$ps_list"
done
socks="$(remote 'ls /run/nuubos/')"
for s in $QA_SOCKS; do
    check "socket $s.sock" grep -qx "$s.sock" <<<"$socks"
done
# An unclean-start record written during this boot = the previous start
# did not end cleanly (crash, freeze, power cut).
unclean="$(remote 'b=$(( $(date +%s) - $(cut -d. -f1 /proc/uptime) )); for f in /state/diagnostics/unclean/*.txt; do [ -e "$f" ] || continue; [ $(date -r "$f" +%s) -ge $b ] && echo "$f"; done')"
check "no unclean-start record from this boot${unclean:+ ($unclean)}" test -z "$unclean"
# Home must come up at the first try: with a TV it once ended because the
# splash still had the display, and the start took a second more (2026-12-27).
if ui_direct; then
    again="$(remote 'grep -h "nuubUI exited with\|not lit" "/proc/$(pidof nuubui-home)/fd/2"')"
    check "Home started once${again:+ ($again)}" test -z "$again"
fi
qa_log "uptime $(remote 'cut -d" " -f1 /proc/uptime')s"
qa_done
