# title: Every bundled core loads, starts and survives a file that is no game (no BIOS, no game needed)
# level: nightly
# layer: D
# timeout: 120
# Most of the cores without a test game need a BIOS we cannot ship: a crash or a
# missing symbol after an update shows here all the same. It does not count
# as coverage (coverage/inventory.py): only a game that runs does.
qa_require_idle
P="$REPO/.cache/nuubos/core-probe"
[ -x "$P" ] || qa_skip "no core-probe: tests/qa/device/build.sh"
qa_restore 'rm -rf /tmp/qa-probe'
remote 'rm -rf /tmp/qa-probe; mkdir -p /tmp/qa-probe' >/dev/null
remote 'cat > /tmp/qa-probe/core-probe' < "$P"
# Three at a time, each core in a folder of its own.
out="$(remote 'cd /tmp/qa-probe; chmod 755 core-probe; ls /usr/lib/libretro/*.so | xargs -P 3 -n 1 sh -c "d=/tmp/qa-probe/\$(basename \$0); mkdir -p \$d; ./core-probe \$d \$0; rm -rf \$d"')"
# The C128 core waits for ever without its ROMs: emud asks for them before it
# starts (bios.conf "required"), so there it only has to start (S).
grep -q '^c128|required|' "$REPO/package/nuubos/nuubos-emulation/src/bios.conf" &&
    out="$(sed 's/^BAD \(vice_x128_libretro.so\) hangs after "LIS"$/ok \1 waits for its ROMs/' <<<"$out")"
n="$(remote 'ls /usr/lib/libretro/*.so | wc -l' | tail -n1)"
ok="$(grep -c '^ok ' <<<"$out")"
grep '^BAD' <<<"$out"
check "$ok of $n cores load, start and take or refuse the file" test "$n" -gt 0 -a "$ok" = "$n"
qa_done
