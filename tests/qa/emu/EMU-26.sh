# title: The user's own bezel and a shader made for muOS: seen on the screen with Vulkan and with OpenGL, the bezel in the standalone PSP emulator too (QA profile)
# level: nightly
# layer: D
# needs: qa-profile drm-grab
# covers: daemon:emud:GAME_SET daemon:emud:GAME_SETTINGS
# timeout: 180
# User, 2027-01-01. The names, folders and the other screens' shapes are in
# the host test game-settings.py, more shaders in frag-shader.sh: here what
# the screen shows. The image is a magenta band, the shader paints green.
qa_require_idle
qa_needs drm-grab
qa_in_qa_profile || { qa_bad "not in the QA profile"; qa_done; }
game="$(remote 'nuubos-libraryctl games system:nes' | sed -n 's/^game=//p' | head -n1 | cut -f1)"
psp="$(remote 'nuubos-libraryctl games system:psp' | sed -n 's/^game=//p' | head -n1 | cut -f1)"
[ -n "$game" ] || qa_skip "no NES game"
mode="$(remote 'for c in /sys/class/drm/card*-*; do [ "$(cat $c/enabled 2>/dev/null)" = enabled ] && head -n1 $c/modes && break; done')"
set_all() { remote "nuubos-emuctl game-set $1 $2 bezel '$3'; nuubos-emuctl game-set $1 $2 filter '$4'; nuubos-emuctl game-set $1 $2 video '$5'" >/dev/null; }
qa_restore "rm -f /userdata/bezels/qa-band.png /userdata/shaders/qa-green.frag"
qa_restore "nuubos-emuctl game-set $game nes bezel ''; nuubos-emuctl game-set $game nes filter ''; nuubos-emuctl game-set $game nes video ''; true"
[ -z "$psp" ] || qa_restore "nuubos-emuctl game-set $psp psp bezel ''; true"
qa_restore 'nuubos-emuctl status | grep -q "^state=running" && nuubos-emuctl quit; true'
python3 - "$mode" <<'P' | remote 'cat > /userdata/bezels/qa-band.png'
import struct, sys, zlib
w, h = map(int, sys.argv[1].split('x'))
band = h * 6 // 100
raw = b''.join(b'\0' + (b'\xff\0\xff\xff' if y < band else b'\0\0\0\0') * w for y in range(h))
part = lambda k, d: struct.pack('>I', len(d)) + k + d + struct.pack('>I', zlib.crc32(k + d))
sys.stdout.buffer.write(b'\x89PNG\r\n\x1a\n' + part(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6, 0, 0, 0))
                        + part(b'IDAT', zlib.compress(raw)) + part(b'IEND', b''))
P
printf 'void main() {\n  gl_FragColor = vec4(0.0, 1.0, 0.0, 1.0) + texture2D(u_tex, v_uv) * 0.001;\n}\n' | remote 'cat > /userdata/shaders/qa-green.frag'
offered="$(remote "nuubos-emuctl game-settings $game nes")"
check "both are offered" bash -c "grep -qx 'user_bezel=qa-band' <<<'$offered' && grep -qx 'user_filter=qa-green' <<<'$offered'"
# Share (%) of the screen that is magenta and green.
shares() {
    ui_shot "$1" >/dev/null 2>&1
    python3 - "$QA_RUN/shots/$1.ppm" <<'P'
import sys
d = open(sys.argv[1], 'rb').read()
f = d.split(None, 4)
p = d[len(d) - int(f[1]) * int(f[2]) * 3:]
n = m = g = 0
for i in range(0, len(p) - 2, 3 * 7):
    r, v, b = p[i], p[i + 1], p[i + 2]
    n += 1; m += r > 200 and v < 60 and b > 200; g += r < 60 and v > 200 and b < 60
print(round(100 * m / n), round(100 * g / n))
P
}
play() { # play GAME SYSTEM: started and on the screen
    check "$2 starts" test "$(remote "nuubos-emuctl launch $1 new")" = OK
    for _ in $(seq 1 20); do [ "$(remote 'nuubos-emuctl status' | kv state)" = running ] && break; sleep 0.5; done
    sleep 6
}
stop() { remote 'nuubos-emuctl quit' >/dev/null; for _ in $(seq 1 40); do qa_idle && break; sleep 0.5; done; }
for video in vulkan gl; do
    set_all "$game" nes user:qa-band user:qa-green $video
    play "$game" nes
    read -r magenta green <<<"$(shares "own-look-$video")"
    check "$video: the bezel is drawn over the game (band $magenta % of the screen, 5-7)" test "${magenta:-0}" -ge 5 -a "${magenta:-0}" -le 7
    check "$video: the muOS shader paints the picture (green $green %)" test "${green:-0}" -ge 40
    stop
done
if [ -n "$psp" ]; then
    remote "nuubos-emuctl game-set $psp psp bezel user:qa-band" >/dev/null
    play "$psp" psp
    read -r magenta _ <<<"$(shares own-look-psp)"
    check "psp: the bezel is drawn around the picture (band $magenta %, 5-7)" test "${magenta:-0}" -ge 5 -a "${magenta:-0}" -le 7
    stop
fi
qa_done
