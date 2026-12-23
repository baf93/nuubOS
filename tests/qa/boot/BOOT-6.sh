# title: Fast Startup's DRAM mark held while running, sound server up, no init lock kept by a daemon
# level: nightly
# layer: D
# timeout: 30
# The SPL's mark in RTC GP0 is given back only by a clean stop
# (S04nuubos-dram-blob, docs/dev/platform.md "Fast Startup").
gp0="$(remote '/usr/libexec/nuubos-boot-stages' | sed -n 's/^rtc_gp0=//p')"
check "RTC GP0 readable ($gp0)" test -n "$gp0"
check "DRAM mark not set while running" test "$gp0" != 0x4e440001
check "PipeWire socket present" remote '[ -S /run/nuubos/pipewire/pipewire-0 ]'
check "WirePlumber answers" remote 'XDG_RUNTIME_DIR=/run/nuubos/pipewire wpctl status >/dev/null'
# A daemon that inherited an init script's lock blocks its next start for
# good (wpa_cli, 2026-12-23: nuubos-systemd stuck after the first wake).
held="$(remote 'ls -l /proc/[0-9]*/fd 2>/dev/null | grep -c "status-wpa.lock"')"
check "Wi-Fi event listener lock free (holders: $held)" test "$held" = 0
qa_done
