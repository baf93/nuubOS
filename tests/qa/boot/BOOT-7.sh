# title: From the start of the chip to Home's first picture in 2.5 s at most
# level: nightly
# layer: D
# timeout: 30
# The limit is the maintainer's (docs/dev/minimal-stack.md "Boot time limit").
# With Fast Startup and after a clean stop; a full DRAM training is 5 s more and
# only the part from Linux on counts then. Before Linux: not known any more after
# a sleep, the counter starts again.
stages="$(remote '/usr/libexec/nuubos-boot-stages')"
before="$(sed -n 's/^before_linux_s=//p' <<<"$stages")"
dram="$(sed -n 's/^dram_init_s=//p' <<<"$stages")"
shown="$(remote 'cat /run/nuubos/home-shown 2>/dev/null')"
[ -n "$shown" ] || qa_skip "no home-shown (labwc, or a nuubUI before 2026-12-25)"
check "Linux to Home's first picture: $shown s (1.7 at most)" awk "BEGIN{exit !($shown <= 1.7)}"
if awk "BEGIN{exit !(${before:-0} <= 0)}"; then
    qa_log "slept since the start: the time before Linux is not known"
elif awk "BEGIN{exit !(${dram:-0} > 2)}"; then
    qa_log "full DRAM training (${dram} s): the whole start is not checked"
else
    total="$(awk "BEGIN{printf \"%.2f\", $before + $shown}")"
    check "Whole start: $total s (2.5 at most)" awk "BEGIN{exit !($total <= 2.5)}"
fi
qa_done
