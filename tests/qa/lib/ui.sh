#!/usr/bin/env bash
# UI on the console (docs/dev/qa.md "UI"): one persistent virtual pad
# (/tmp/uinput-nav @, fed through a FIFO: a single "controller connected"),
# screen captures (/tmp/drm-grab), Home's ui-context.

ui_ctx() { remote 'cat /run/nuubos/ui-context 2>/dev/null' </dev/null; }
ui_pid() { remote 'pidof nuubui-home' </dev/null; }
# Minimal stack (docs/dev/minimal-stack.md): nuubUI straight on the display, the
# Quick Menu is a thread of it and there is no labwc.
ui_direct() { remote 'nuubos-ui-direct running 2>/dev/null' </dev/null; }
qm_pid() { if ui_direct; then ui_pid; else remote 'pidof nuubos-quick-menu' </dev/null; fi; }
ui_compositor() { ui_direct || remote 'pidof labwc >/dev/null' </dev/null; }

# The tests' key paths are those of nuubOS's own rows: with a theme that has a
# Home of its own chosen, "up, up, down" ends elsewhere (UI-8, 2026-12-26).
# ui_theme ID [MOOD]: chosen for this test, the profile's own comes back.
ui_theme() {
    local id was; id="$(qa_profile_id)"; was="$(remote "nuubos-themectl selected $id" </dev/null)"
    [ "$(kv id <<<"$was") $(kv mood <<<"$was")" = "$1 ${2:-$(kv mood <<<"$was")}" ] && return 0
    [ -n "${QA_THEME_WAS:-}" ] || { QA_THEME_WAS=1; qa_restore "nuubos-themectl select $id $(kv id <<<"$was") $(kv mood <<<"$was") >/dev/null"; }
    remote "nuubos-themectl select $id $1 ${2:-}" </dev/null >/dev/null; sleep "${QA_THEME_S:-4}"
}
ui_pad_start() {
    [ -n "${QA_THEME_KEEP:-}" ] || ui_theme nuubos
    remote 'rm -f /tmp/qa-nav; mkfifo /tmp/qa-nav; (sleep 100000 > /tmp/qa-nav &) ; (/tmp/uinput-nav @ < /tmp/qa-nav > /tmp/qa-nav.log 2>&1 &)' </dev/null
    sleep 2   # the pad appears, its toast goes
}
# ui_press PATTERN [INTERVAL_MS]: R L U D A B N W S E M + - [ ] Q P (uinput-nav; Q = Menu+Start, P = Menu+L2)
ui_press() { remote "echo '$1 ${2:-250}' > /tmp/qa-nav" </dev/null; sleep "$(python3 -c "print(${#1} * ${2:-250} / 1000 + 0.6)")"; }
ui_pad_stop() {
    remote 'pkill -f "uinput-nav [@]"; pkill -f "sleep 10000[0]"; rm -f /tmp/qa-nav' </dev/null
}
ui_wait_ctx() {  # ui_wait_ctx CONTEXT SECONDS
    for _ in $(seq 1 "$2"); do [ "$(ui_ctx)" = "$1" ] && return 0; sleep 1; done; return 1
}
# nuubos-screenshot's PNG (8-bit RGB, no filter) -> PPM
ui_png2ppm() {
    python3 -c '
import struct, sys, zlib
d = sys.stdin.buffer.read(); at = 8; z = b""; w = h = 0
while at + 8 <= len(d):
    n, kind = struct.unpack(">I4s", d[at:at + 8]); body = d[at + 8:at + 8 + n]; at += n + 12
    if kind == b"IHDR": w, h = struct.unpack(">II", body[:8])
    if kind == b"IDAT": z += body
if w:
    raw = zlib.decompress(z); s = w * 3 + 1
    if any(raw[y * s] for y in range(h)): sys.exit("filtered PNG")
    sys.stdout.buffer.write(b"P6\n%d %d\n255\n" % (w, h) + b"".join(raw[y * s + 1:(y + 1) * s] for y in range(h)))'
}
# ui_shot NAME: what is on the screen -> $QA_RUN/shots/NAME.ppm
ui_shot() {
    mkdir -p "$QA_RUN/shots"
    if ui_direct; then # the menu is on a plane of its own: the console's tool puts the planes together
        remote "nuubos-screenshot --quiet /tmp/qa-shot-$1-d >/dev/null 2>&1; cat /tmp/qa-shot-$1-d/*.png; rm -rf /tmp/qa-shot-$1-d" </dev/null | ui_png2ppm > "$QA_RUN/shots/$1.ppm"
        [ -s "$QA_RUN/shots/$1.ppm" ]; return
    fi
    remote "/tmp/drm-grab /dev/dri/card0 /tmp/qa-shot-$1 >/dev/null 2>&1; cat /tmp/qa-shot-$1-crtc0.ppm; rm -f /tmp/qa-shot-$1-*" </dev/null > "$QA_RUN/shots/$1.ppm"
    [ -s "$QA_RUN/shots/$1.ppm" ]
}
# ui_shot_check NAME [PREVIOUS]: not blank, and different from PREVIOUS.
ui_shot_check() {
    python3 - "$QA_RUN/shots/$1.ppm" "${2:+$QA_RUN/shots/$2.ppm}" <<'PY'
import sys
def load(p):
    d = open(p, 'rb').read()
    parts = d.split(b'\n', 3)
    w, h = map(int, parts[1].split()); px = parts[3]
    return w, h, px
w, h, px = load(sys.argv[1])
step = max(1, len(px) // 3 // 20000)
samples = [px[i*3:i*3+3] for i in range(0, len(px)//3, step)]
distinct = len(set(samples))
lum = sum(sum(s) for s in samples) / (3 * len(samples))
ok = distinct > 8 and lum > 3
msg = '%dx%d, %d distinct colours, mean level %.0f' % (w, h, distinct, lum)
if len(sys.argv) > 2 and sys.argv[2]:
    w2, h2, px2 = load(sys.argv[2])
    if (w2, h2) == (w, h):
        diff = sum(1 for i in range(0, len(px)//3, step) if px[i*3:i*3+3] != px2[i*3:i*3+3]) / len(samples)
        msg += ', %.0f%% differs from the previous screen' % (diff * 100)
        ok = ok and diff > 0.01
print(msg)
sys.exit(0 if ok else 1)
PY
}
# ui_shot_same NAME OTHER: the same screen (under 1 % of samples differ: the
# status bar's clock and battery may change in between).
ui_shot_same() {
    python3 - "$QA_RUN/shots/$1.ppm" "$QA_RUN/shots/$2.ppm" <<'PY'
import sys
a, b = (open(p, 'rb').read().split(b'\n', 3) for p in sys.argv[1:3])
if a[1] != b[1]:
    print('sizes differ'); sys.exit(1)
pa, pb = a[3], b[3]
step = max(1, len(pa) // 3 // 20000)
n = range(0, len(pa) // 3, step)
diff = sum(1 for i in n if pa[i*3:i*3+3] != pb[i*3:i*3+3]) / len(n)
print('%.1f%% differs' % (diff * 100))
sys.exit(0 if diff < 0.01 else 1)
PY
}
# ui_shot_pixels NAME OTHER: how many pixels differ, every pixel compared,
# below the status bar (top 10 %: clock, battery). For small changes such as
# a text caret that the sampled checks above cannot see.
ui_shot_pixels() {
    python3 - "$QA_RUN/shots/$1.ppm" "$QA_RUN/shots/$2.ppm" <<'PY'
import sys
a, b = (open(p, 'rb').read().split(b'\n', 3) for p in sys.argv[1:3])
if a[1] != b[1]:
    print(-1); sys.exit(0)
w, h = map(int, a[1].split())
start = (h // 10) * w * 3
pa, pb = a[3][start:], b[3][start:]
print(sum(1 for i in range(0, len(pa), 3) if pa[i:i+3] != pb[i:i+3]))
PY
}
# ui_shot_region NAME OTHER X0 Y0 X1 Y1: pixels that differ inside a box
# given in fractions of the screen (a marquee elsewhere does not count).
ui_shot_region() {
    python3 - "$QA_RUN/shots/$1.ppm" "$QA_RUN/shots/$2.ppm" "$3" "$4" "$5" "$6" <<'PY'
import sys
a, b = (open(p, 'rb').read().split(b'\n', 3) for p in sys.argv[1:3])
if a[1] != b[1]:
    print(-1); sys.exit(0)
w, h = map(int, a[1].split())
x0, y0, x1, y1 = (float(v) for v in sys.argv[3:7])
n = 0
for y in range(int(y0 * h), int(y1 * h)):
    for x in range(int(x0 * w), int(x1 * w)):
        i = (y * w + x) * 3
        if a[3][i:i+3] != b[3][i:i+3]:
            n += 1
print(n)
PY
}
# ui_shot_until NAME SECONDS CHECK...: takes NAME again every half second
# until CHECK (e.g. ui_shot_same NAME top) passes or SECONDS pass: the UI
# settles later under load, a fixed sleep made UI-4/UI-5 flaky. Prints the
# last CHECK's output, returns its status.
ui_shot_until() {
    local name=$1 end=$((SECONDS + $2)) out rc; shift 2
    while :; do
        ui_shot "$name"; out="$("$@")"; rc=$?
        if [ "$rc" = 0 ] || [ "$SECONDS" -ge "$end" ]; then break; fi
        sleep 0.5
    done
    printf '%s\n' "$out"; return "$rc"
}
export -f ui_direct ui_png2ppm ui_shot_region ui_shot_until ui_ctx ui_pid ui_press ui_wait_ctx ui_shot ui_shot_check ui_shot_same ui_shot_pixels
# fx_changed SHOT...: some consecutive pair of captures differs in > 10 % of the
# pixels of the screen's centre (notifications and the overlay excluded).
fx_changed() {
    python3 - "${@/#/$QA_RUN/shots/}" <<'PY'
import sys
def load(p):
    d = open(p + '.ppm', 'rb').read().split(b'\n', 3)
    w, h = map(int, d[1].split())
    return w, h, d[3]
shots = [load(p) for p in sys.argv[1:]]
best = 0
for (w, h, a), (_, _, b) in zip(shots, shots[1:]):
    # The centre only: no notifications (top), no performance overlay (bottom).
    idx = [(y * w + x) for y in range(int(h * 0.25), int(h * 0.80), 4) for x in range(int(w * 0.2), int(w * 0.8), 4)]
    idx = [i for i in idx if i * 3 + 3 <= min(len(a), len(b))]
    diff = sum(1 for i in idx if a[i*3:i*3+3] != b[i*3:i*3+3]) / len(idx)
    best = max(best, diff)
print('%.1f%% of the picture changed' % (best * 100))
sys.exit(0 if best > 0.10 else 1)
PY
}
export -f fx_changed
