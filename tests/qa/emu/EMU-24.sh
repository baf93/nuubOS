# title: PICO-8 Splore: the Controls of the PICO-8 System Settings reach the user's own PICO-8 (QA profile, a stand-in for it)
# level: nightly
# layer: D
# needs: qa-profile evdev-press
# timeout: 90
# covers: system:pico8
# Discord, 2026-12-29: "can't change controls on native pico 8". PICO-8 is not
# ours to ship: a script in its place, on a tmpfs over its folder (the user's
# files stay as they are underneath), writes down what the game gamepad sends.
qa_needs evdev-press
qa_require_idle
qa_in_qa_profile || { qa_bad "not in the QA profile"; qa_done; }
dir=/userdata/bios/pico-8
qa_restore "nuubos-emuctl status | grep -q 'core=pico8_native' && { nuubos-emuctl quit >/dev/null; sleep 2; }; nuubos-emuctl system-set pico8 remap_face_west '' >/dev/null; umount $dir; rm -f /tmp/qa-pico8.ev"
remote_sh <<EOT
mkdir -p $dir
mount -t tmpfs -o size=64k,mode=755 qa-pico8 $dir
echo data > $dir/pico8.dat
cat > $dir/pico8_64 <<'P'
#!/bin/sh
for d in /sys/class/input/event*; do
    [ "\$(cat \$d/device/name)" = "nuubOS Gamepad" ] && exec /bin/cat /dev/input/\${d##*/} > /tmp/qa-pico8.ev
done
P
chmod 755 $dir/pico8_64
EOT
# The keys (type 1) pressed, by code, in what the stand-in has read.
sent() {
    remote "/tmp/evdev-press gpio-keys-gamepad 308 200 >/dev/null 2>&1; sleep 0.4; base64 /tmp/qa-pico8.ev" | python3 -c '
import base64, struct, sys
b = base64.b64decode(sys.stdin.read())
e = [struct.unpack("<HHi", b[i + 16:i + 24]) for i in range(0, len(b) - 23, 24)]
print(" ".join(str(c) for t, c, v in e if t == 1 and v == 1))'
}
splore() { # splore TEXT CODE
    check "$1: Splore starts" test "$(remote 'nuubos-emuctl splore')" = OK || return
    sleep 1.5
    got="$(sent)"
    check "$1: left button is ${got:-nothing}" test "$got" = "$2"
    remote 'nuubos-emuctl quit' >/dev/null
    for _ in $(seq 1 10); do qa_idle && break; sleep 0.5; done
}
remote "nuubos-emuctl system-set pico8 remap_face_west ''" >/dev/null
splore "as it is" 308
check "Controls: left button = O" test "$(remote 'nuubos-emuctl system-set pico8 remap_face_west menu_confirm')" = OK
splore "changed" 304
qa_done
