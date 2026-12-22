#!/usr/bin/env bash
# Input latency measurement on a console (development only; docs/dev/input.md
# "Input latency"). From the repo, with NUUBOS_ASKPASS/PATH of the console set:
#   tools/latency/run.sh root@IP [TRIALS] [SYSTEM] [CORE]
#   tools/latency/run.sh root@IP SECONDS SYSTEM pacing [GAME_ID]
#     (frame pacing of the system's first game, or GAME_ID, with its own core)
# Builds the probe core and latency-probe (Buildroot cross compiler in
# nuubos-dev:0.5), activates the console's QA profile (LAT_PROFILE=ID; without
# it a temporary profile is created and removed), bind-mounts
# the probe core over CORE (default fceumm) and launches the first game of
# SYSTEM (default nes) in it, runs latency-probe, then quits, unmounts and
# removes the profile (the user's profile is active again). Results in
# output/latency/<stamp>-<target>.txt.
# A/B of emud's per-system choices without a rebuild: LAT_RA_ENV="VAR=1 ..."
# (exported to RetroArch) and LAT_RA_SED='s/^key = .*/key = "v"/' (applied to
# session.cfg) put a wrapper over /usr/bin/retroarch for the run.
# LAT_SLOT=N: launch from the QA profile's state N instead of a new boot (heavy scenes).
# LAT_AUDIO=1: press -> sound in the PipeWire graph instead of the picture
# (the probe core's tone; latency-probe audio).
set -u
cd "$(dirname "$0")/../.."
T="${1:?target root@IP}"; N="${2:-40}"; SYS="${3:-nes}"; CORE="${4:-fceumm}"; GAME="${5:-}"
OUT="output/latency/$(date -u +%Y%m%dT%H%M%SZ)-${T#*@}.txt"
mkdir -p output/latency
r() { ssh -o ConnectTimeout=5 "$T" "$@"; }
kv() { sed -n "s/^$1=//p" | head -n 1; }

docker run --rm --user "$(id -u):$(id -g)" -v "$PWD:/workspace" -w /workspace nuubos-dev:0.5 sh -c '
G=output/h700/host/bin/aarch64-buildroot-linux-gnu-gcc
$G -O2 -Wall -Wextra -shared -fPIC -Ioutput/h700/build/retroarch-1.22.2/libretro-common/include \
    -o .cache/nuubos/latency_probe_libretro.so tools/latency/probe_core.c &&
$G -O2 -Wall -Wextra -I/workspace/output/h700/staging/usr/include/libdrm \
    -o .cache/nuubos/latency-probe tools/latency/latency-probe.c -ldrm -lasound' || exit 1
[ "${LAT_AUDIO:-}" = 1 ] && LAT_RA_ENV="${LAT_RA_ENV:-} NUUBOS_PROBE_AUDIO=1"

[ "$(r 'nuubos-emuctl status' | kv state)" = idle ] || { echo "console busy: not idle"; exit 1; }
st="$(r 'nuubos-usersctl status')"
orig="$(kv active <<<"$st")"; def="$(kv default_user <<<"$st")"; mode="$(kv login_mode <<<"$st")"
if [ -n "${LAT_PROFILE:-}" ]; then
    qa="$LAT_PROFILE"
else
    qa="$(r 'nuubos-usersctl create QA' | sed -n 's/^OK //p')"
    [ -n "$qa" ] || { echo "QA profile not created"; exit 1; }
fi
cleanup() {
    r 'nuubos-emuctl quit' >/dev/null 2>&1
    for _ in $(seq 1 20); do [ "$(r 'nuubos-emuctl status' | kv state)" = idle ] && break; sleep 1; done
    [ "$CORE" = pacing ] || r "umount /usr/lib/libretro/${CORE}_libretro.so 2>/dev/null"
    [ -n "${LAT_RA_ENV:-}${LAT_RA_SED:-}" ] && r "umount /usr/bin/retroarch 2>/dev/null; rm -rf /tmp/lat-retroarch /tmp/lat-ra"
    r "rm -f /tmp/latency-probe /tmp/latency_probe_libretro.so"
    r "nuubos-usersctl activate $orig" >/dev/null
    [ -n "$def" ] && r "nuubos-usersctl set-default $def" >/dev/null
    [ -n "$mode" ] && r "nuubos-usersctl set-login-mode $mode" >/dev/null
    [ -n "${LAT_PROFILE:-}" ] || r "nuubos-usersctl delete $qa" >/dev/null
    echo "QA profile done, $orig active: $(r 'nuubos-usersctl status' | kv active)"
}
trap cleanup EXIT
[ "$(r "nuubos-usersctl activate $qa")" = OK ] || { echo "QA profile not activated"; exit 1; }
scp -q .cache/nuubos/latency-probe .cache/nuubos/latency_probe_libretro.so "$T:/tmp/" || exit 1
if [ -n "${LAT_RA_ENV:-}${LAT_RA_SED:-}" ]; then
    printf '#!/bin/sh\nexport %s\n[ -n %q ] && sed -i %q /run/nuubos/emulation/session.cfg\nexec /tmp/lat-ra/retroarch "$@"\n' \
        "${LAT_RA_ENV:-NUUBOS_LAT_WRAP=1}" "${LAT_RA_SED:-}" "${LAT_RA_SED:-}" > .cache/nuubos/lat-retroarch
    scp -q .cache/nuubos/lat-retroarch "$T:/tmp/lat-retroarch" || exit 1
    r "mkdir -p /tmp/lat-ra && cp /usr/bin/retroarch /tmp/lat-ra/retroarch && chmod 755 /tmp/lat-retroarch && mount --bind /tmp/lat-retroarch /usr/bin/retroarch" || exit 1
fi
[ "$CORE" = pacing ] || r "mount --bind /tmp/latency_probe_libretro.so /usr/lib/libretro/${CORE}_libretro.so" || exit 1
game="${GAME:-$(r "nuubos-libraryctl games system:$SYS" | sed -n 's/^game=//p' | head -n 1 | cut -f1)}"
[ -n "$game" ] || { echo "no $SYS game"; exit 1; }
[ "$(r "nuubos-emuctl launch $game ${LAT_SLOT:+slot:}${LAT_SLOT:-new}")" = OK ] || { echo "launch failed"; exit 1; }
for _ in $(seq 1 30); do [ "$(r 'nuubos-emuctl status' | kv state)" = running ] && break; sleep 1; done
sleep "${LAT_WAIT:-10}"  # LAT_WAIT: seconds before measuring (attract demos)
{
    echo "# $T $SYS/$CORE $(r 'cat /usr/share/nuubos/build-serial; uname -r' | tr '\n' ' ')"
    echo "# wrapper: env=${LAT_RA_ENV:-} sed=${LAT_RA_SED:-}"
    r 'grep -E "video_frame_delay|video_swap_interval|video_max_swapchain|NUUBOS" /run/nuubos/emulation/session.cfg' | sed 's/^/# /'
    if [ "$CORE" = pacing ]; then
        r 'nuubos-emuctl status' | grep -E '^(game|core|fps)=' | sed 's/^/# /'
        r "/tmp/latency-probe pacing $N"
    else
        if [ "${LAT_AUDIO:-}" = 1 ]; then
            r "PIPEWIRE_PROPS='{ stream.capture.sink = true }' /tmp/latency-probe audio $N"
        else
            r "/tmp/latency-probe $N"
        fi
    fi
} | tee "$OUT"
echo "saved $OUT"
