# title: The OpenGL driver draws what a program asks for: uploaded textures, uniform blocks, framebuffers told to be no longer needed
# level: nightly
# layer: D
# timeout: 120
# Mesa patches 0021 (gl-upload), 0022 (gl-discard-pixels), 0023 (gl-block-pixels):
# pictures drawn without a window and read back, every pixel compared. Each
# program has its own control pictures; gl-upload finds a planted wrong pixel.
qa_require_idle
for t in gl-upload gl-discard-pixels gl-block-pixels; do [ -x "$REPO/.cache/nuubos/$t" ] || qa_skip "no $t (run tests/qa/device/build.sh)"; done
qa_restore 'rm -rf /tmp/qa-gl'
remote 'mkdir -p /tmp/qa-gl'
for t in gl-upload gl-discard-pixels gl-block-pixels; do remote "cat > /tmp/qa-gl/$t && chmod +x /tmp/qa-gl/$t" < "$REPO/.cache/nuubos/$t"; done
faults() { remote 'dmesg | grep -cE "panfrost.*(fault|timeout)"'; }
before="$(faults)"
out="$(remote '/tmp/qa-gl/gl-upload 15')"
check "uploads: $(tail -n1 <<<"$out" | cut -c1-80)" grep -q '^ok: ' <<<"$out"
check "uploads: a planted wrong pixel is found" bash -c "remote '/tmp/qa-gl/gl-upload 4 wrong' | grep -q '^FAILED'"
for t in gl-discard-pixels gl-block-pixels; do
    out="$(remote "/tmp/qa-gl/$t")"
    qa_log "$(grep WRONG <<<"$out" | sort | uniq -c | head -n 5)"
    check "$t: $(tail -n1 <<<"$out")" grep -q '^COMPLETE .*, 0 wrong, 0 controls wrong' <<<"$out"
done
check "no GPU fault" test "$(faults)" = "$before"
qa_done
