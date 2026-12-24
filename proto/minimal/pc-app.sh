#!/usr/bin/env bash
# From pc-run.py (sh:): any Wayland program on nuubUI's screen for $1 seconds, no GPU to be seen: pc-app.sh SECONDS PROGRAM...
# LIBS=DIR: libraries laid over /usr/lib. Its output: $OUT/app.log
S="$1"; shift
( [ -z "${PC_CGROUP:-}" ] || echo "$BASHPID" > "$PC_CGROUP/cgroup.procs"
  exec bwrap --bind / / --dev /dev --bind /tmp /tmp --bind "$TMP/run/nuubos/wayland-runtime" /run/user/"$(id -u)" ${LIBS:+--overlay-src /usr/lib --overlay-src "$LIBS" --ro-overlay /usr/lib} --unsetenv DISPLAY \
	--setenv XDG_RUNTIME_DIR /run/user/"$(id -u)" --setenv WAYLAND_DISPLAY wayland-0 --die-with-parent --unshare-net timeout "$S" "$@" >"$OUT/app.log" 2>&1 ) &
