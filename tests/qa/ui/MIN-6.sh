# title: Minimal stack: a decoder's pictures (NV12) go straight on the display, as a PC stream's do, full screen and scaled
# level: nightly
# layer: D
# needs: qa-profile
# timeout: 90
# 2026-12-26: Moonlight's video was refused ("import failed"): the DE33 driver
# listed no NV12 (kernel 0128) and gamewl asked for it before the display was
# lit. mpv's dmabuf-wayland gives the pictures the same way: a subsurface,
# linux-dmabuf version 3 or 4. The picture's colours on the panel itself are not
# seen here: nuubos-screenshot does the plane's work in software.
ui_direct || qa_skip "the UI runs on labwc (nuubos-ui-direct on, then restart)"
command -v ffmpeg >/dev/null || qa_skip "no ffmpeg on this PC"
qa_require_idle
qa_in_qa_profile || { qa_bad "not in the QA profile"; qa_done; }
pid="$(ui_pid)"
qa_restore 'kill $(cat /tmp/qa-mpv.pid 2>/dev/null) 2>/dev/null; rm -f /tmp/qa-nv12-*.mp4 /tmp/qa-mpv.*; true'
t0="$(remote 'cut -d. -f1 /proc/uptime')"
ui_shot m6home
# Not 720 wide: mpv patch 0002 copies that one (tools/moonlight-vdec shows it).
for size in 640x480 1280x720; do
    f="qa-nv12-$size.mp4"
    ffmpeg -v error -f lavfi -i "testsrc2=s=$size:r=60" -t 12 -c:v libx264 -preset veryfast -pix_fmt yuv420p -y "$QA_RUN/$f" </dev/null || { qa_bad "$f: ffmpeg"; continue; }
    remote "cat > /tmp/$f" < "$QA_RUN/$f"
    remote "export XDG_RUNTIME_DIR=/run/nuubos/wayland-runtime WAYLAND_DISPLAY=wayland-0; mpv --no-config --no-audio --fullscreen --vo=dmabuf-wayland --hwdec=v4l2request /tmp/$f >/tmp/qa-mpv.log 2>&1 </dev/null & echo \$! > /tmp/qa-mpv.pid" </dev/null
    sleep 4; ui_shot m6a; sleep 0.5; ui_shot m6b
    check "$size: decoded by the hardware" remote 'grep -q "Using hardware decoding (v4l2request)" /tmp/qa-mpv.log'
    check "$size: still running, not refused" remote 'kill -0 $(cat /tmp/qa-mpv.pid)'
    r="$(ui_shot_check m6a m6home)"; check "$size: on the screen: $r" test $? = 0
    r="$(ui_shot_pixels m6b m6a)"; check "$size: it moves ($r pixels)" test "$r" -gt 500
    check "$size: the display reads it itself" remote "tail -n 40 /proc/$pid/fd/2 | grep -a -q 'buffer ${size} NV12'"
    remote 'kill $(cat /tmp/qa-mpv.pid)'; ui_wait_ctx home 5; sleep 1
done
bad="$(remote dmesg | sed 's/^\[ *//; s/\]//' | awk -v t="$t0" '$1 > t' | grep -E 'cedrus.*(timed out|error)|iommu.*fault|sun4i.*(rror|WARN)' | head -n3)"
check "no fault of the decoder or the display${bad:+: $bad}" test -z "$bad"
check "nuubUI is the same process" test "$(ui_pid)" = "$pid"
qa_done
