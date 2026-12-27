# title: Preemptive Frames keep the game picture at the screen size (RetroArch 0017)
# level: nightly
# layer: D
# needs: qa-profile
# changes: qa-profile
# covers: daemon:emud:LAUNCH daemon:emud:QUIT
# timeout: 150
# Bug (Discord, RG34XX SP): with Preemptive Frames saved as on, a game came out
# zoomed in. RetroArch presented a core frame from preempt_init() before it
# accepted the compositor's configure events, so the Wayland buffer stayed at
# its first size (810x540 on a 720x480 panel) and the game plane was placed
# larger than the screen. The plane must end up the panel's size.
# Runs in the QA profile only (docs/dev/qa.md).
qa_require_idle
qa_in_qa_profile || qa_skip "not in the QA profile: refusing to touch settings"
id="$(remote 'nuubos-libraryctl games system:snes' | sed -n 's/^game=//p' | awk -F'\t' '{print $1}' | head -n 1)"
[ -n "$id" ] || qa_skip "no SNES game on this console"
cfg="/userdata/users/$(qa_profile_id)/appdata/retroarch/retroarch.cfg"

# RetroArch writes the profile's config on its first exit: run the game once.
[ "$(remote "nuubos-emuctl launch $id new")" = OK ] || qa_skip "the game did not launch in the QA profile"
for _ in $(seq 1 20); do [ "$(kv state <<<"$(remote 'nuubos-emuctl status')")" = running ] && break; sleep 1; done
remote 'nuubos-emuctl quit' >/dev/null
for _ in $(seq 1 20); do qa_idle && break; sleep 1; done
check "the QA profile has a RetroArch config" remote "test -f $cfg"

mounted=0
remote 'grep -q debugfs /proc/mounts' || { remote 'mount -t debugfs none /sys/kernel/debug' && mounted=1; }
[ "$mounted" = 1 ] && qa_restore 'umount /sys/kernel/debug; true'
# The QA profile stays (2026-12-21): its config comes back, else every later
# game there runs its frames twice (Dreamcast 22 fps for 55, 2026-12-25).
remote "cp $cfg /tmp/qa-emu8.cfg"
qa_restore "[ -s /tmp/qa-emu8.cfg ] && cp /tmp/qa-emu8.cfg $cfg && rm -f /tmp/qa-emu8.cfg; nuubos-emuctl game-set $id snes core ''; true"
# Both keys are needed: preempt_init() does nothing with 0 frames. Set or append each.
for kv_ in 'preemptive_frames_enable = "true"' 'run_ahead_frames = "1"'; do
    key="${kv_%% =*}"
    remote "grep -q '^$key ' $cfg && sed -i 's/^$key = .*/$kv_/' $cfg || echo '$kv_' >> $cfg"
done
qa_log "config: $(remote "grep -E '^(preemptive_frames_enable|run_ahead_frames|run_ahead_enabled) ' $cfg" | tr '\n' ' ')"
qa_touched "Preemptive Frames on in the QA profile's RetroArch config, put back at the end"

# Every installed SNES core named in the bug reports: the default (snes9x) and
# Beetle Supafaust. A core that is not installed is skipped, never installed.
for core in snes9x mednafen_supafaust; do
    if ! remote "ls /userdata/retroarch/cores/${core}_libretro.so /usr/lib/libretro/${core}_libretro.so 2>/dev/null | grep -q ."; then
        qa_log "$core: not installed, skipped"
        continue
    fi
    remote "nuubos-emuctl game-set $id snes core $core" >/dev/null
    check "$core: game launched with Preemptive Frames on" test "$(remote "nuubos-emuctl launch $id new")" = OK
    # The oversized buffer shows as the game plane placed larger than the screen,
    # and only once the game has settled (labwc composites a screen-sized frame
    # first): wait for it to run and settle, then sample the plane several times;
    # every sample must be the panel's size.
    for _ in $(seq 1 30); do [ "$(kv state <<<"$(remote 'nuubos-emuctl status')")" = running ] && break; sleep 1; done
    sleep 8
    screen="$(remote 'for c in /sys/class/drm/card0-*; do [ "$(cat $c/enabled 2>/dev/null)" = enabled ] && head -n 1 $c/modes && break; done')"
    ok=1 plane=""
    for _ in 1 2 3 4 5; do
        state="$(remote 'cat /sys/kernel/debug/dri/0/state 2>/dev/null')"
        # Only the planes that are on: one that is off keeps its last place.
        plane="$(sed -n '/^plane/,/^crtc\[/p' <<<"$state" | awk '/^plane/{on=0} /^\tcrtc=/{on=!/null/} on && /^\tcrtc-pos=/{sub(/.*crtc-pos=/,""); sub(/\+.*/,""); print}' | grep -v '^0x0$' | sort -u | tr '\n' ' ' | sed 's/ $//')"
        [ -n "$screen" ] && [ "$plane" = "$screen" ] || ok=0
        sleep 1
    done
    qa_log "screen $screen, game plane on screen: $plane"
    check "$core: the game plane ($plane) is the screen size ($screen)" test "$ok" = 1
    remote 'nuubos-emuctl quit' >/dev/null
    for _ in $(seq 1 20); do qa_idle && break; sleep 1; done
    check "$core: back to idle" qa_idle
done
qa_done
