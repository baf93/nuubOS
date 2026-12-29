# title: Games with a motion sensor are played with the left stick, all others are untouched
# level: nightly
# layer: D
# timeout: 60
# libretro-mgba patch 0001. core-tilt makes three tiny cartridges (gyro, tilt,
# Game Boy tilt) in memory, runs them in the console's core and reads what they
# read; a cartridge without a sensor must never have the stick read.
qa_require_idle
[ -x "$REPO/.cache/nuubos/core-tilt" ] || qa_skip "no core-tilt (run tests/qa/device/build.sh)"
qa_restore 'rm -rf /tmp/qa-tilt'
remote 'mkdir -p /tmp/qa-tilt/w && cat > /tmp/qa-tilt/core-tilt && chmod +x /tmp/qa-tilt/core-tilt' < "$REPO/.cache/nuubos/core-tilt"
out="$(remote '/tmp/qa-tilt/core-tilt /usr/lib/libretro/mgba_libretro.so /tmp/qa-tilt/w 2>&1')"
qa_log "$out"
check "the left stick is the gyro and the tilt sensor" grep -q '^tilt: the left stick' <<<"$out"
qa_done
