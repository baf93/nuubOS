# title: A GPU-heavy user shader preset: labwc's late commit gets out of the way, the GPU is kept busy (no frames lost waiting for the vblank deadline)
# level: nightly
# layer: D
# needs: qa-profile
# covers: system:gb
# timeout: 240
# Discord 2026-12-17 (K1aus, RG40XX-V): a 3-pass dot-matrix shader preset
# on the Game Boy ran at 60 fps on 1.0.0 and ~45 since Beacon nightly 1. The
# cause was labwc patch 0009 (late commit, input latency): a frame the
# client commits in time but whose GPU work is not done at the deadline
# misses the vblank. 0009 now turns the late commit off while that happens.
# A synthetic preset (tests/qa/emu/EMU-95.glsl, TAPS texture reads a pixel
# at viewport size) loads the GPU a little past one refresh: with the fix
# the GPU stays busy (CubeXX 51 fps, GPU 97 %), without it frames are lost
# (41 fps, GPU 79 %). The taps scale with the screen's pixels (22 at 720x720).
qa_require_idle
check "performance overlay on in the QA profile (emud measures fps only then)" qa_emu_overlay_on || qa_done
qa="$(qa_profile_id)"
game="$(remote 'nuubos-libraryctl games system:gb' | sed -n 's/^game=//p' | head -n1 | cut -f1)"
[ -n "$game" ] || { qa_log "no Game Boy game on this console: skipped"; qa_done; }
mode="$(remote 'for c in /sys/class/drm/card*-*; do [ "$(cat $c/status 2>/dev/null)" = connected ] && head -n1 $c/modes && break; done')"
w="${mode%x*}"; h="${mode#*x}"
taps="$(python3 -c "print(max(8, round(22 * 518400 / ($w * $h))))")"
qa_log "screen $mode: $taps texture reads a pixel"
dir="/userdata/users/$qa/appdata/retroarch/config/Gambatte"
# panfrost's per-process engine times (fdinfo) count only with profiling on.
prof=/sys/bus/platform/drivers/panfrost/1800000.gpu/profiling
prof_was="$(remote "cat $prof")"
qa_restore "echo ${prof_was:-0} > $prof"
remote "echo 1 > $prof"
qa_restore "rm -f $dir/Gambatte.glslp $dir/EMU-95.glsl; nuubos-emuctl status | grep -q '^state=running' && nuubos-emuctl quit; true"
sed "s/TAPS/$taps/g" "$QA_ROOT/emu/EMU-95.glsl" | remote "mkdir -p $dir && cat > $dir/EMU-95.glsl && printf 'shaders = \"1\"\nshader0 = \"EMU-95.glsl\"\nfilter_linear0 = \"false\"\nscale_type0 = \"viewport\"\nscale0 = \"1.0\"\n' > $dir/Gambatte.glslp"
check "Game Boy launch with the core preset" test "$(remote "nuubos-emuctl launch $game new")" = OK
for _ in $(seq 1 20); do [ "$(remote 'nuubos-emuctl status' | kv state)" = running ] && break; sleep 1; done
check "RetroArch loads the preset" remote "tr '\\0' ' ' < /proc/\$(pidof retroarch | cut -d' ' -f1)/cmdline | grep -q -- '--set-shader $dir/Gambatte.glslp'"
check "a GLSL preset of the user's keeps the session on GL (Vulkan cannot load it)" remote "grep -q '^video_driver = \"gl\"' /run/nuubos/emulation/session.cfg"
sleep 12
# GPU fragment time of RetroArch (panfrost fdinfo) and fps over 6 s.
out="$(remote 'R=$(pidof retroarch | cut -d" " -f1); F=$(grep -l drm-engine-fragment /proc/$R/fdinfo/* | head -n1)
g() { sed -n "s/^drm-engine-fragment:[[:space:]]*\([0-9]*\).*/\1/p" $F; }
a=$(g); s=0; for i in 1 2 3 4 5 6; do sleep 1; s="$s+$(nuubos-emuctl status | sed -n "s/^fps=//p")"; done; b=$(g)
echo "busy=$(( (b - a) / 60000000 ))"; awk "BEGIN { printf \"fps=%.1f\\n\", ($s) / 6 }"')"
busy="$(kv busy <<<"$out")"; fps="$(kv fps <<<"$out")"
qa_log "GPU fragment busy $busy %, $fps fps"
# At full speed there is nothing left to be busy with (on a 1080p TV: 62 %
# at 60 fps, 2026-12-27).
check "the GPU is kept busy, or the speed is full ($busy % fragment, $fps fps; ~79 % when frames are lost)" python3 -c "import sys; sys.exit(0 if ${busy:-0} >= 88 or ${fps:-0} >= 59 else 1)"
check "no frames lost to the vblank deadline ($fps fps; 41 without the fix on the CubeXX)" python3 -c "import sys; sys.exit(0 if ${fps:-0} >= 47 else 1)"
remote 'nuubos-emuctl quit' >/dev/null
for _ in $(seq 1 20); do qa_idle && break; sleep 1; done
check "back to idle" qa_idle
qa_done
