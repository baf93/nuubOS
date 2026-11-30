# title: Rootfs contents: every init script of our packages, every expected core
# level: nightly
# layer: I
# timeout: 60
T="$REPO/output/h700/target"
[ -d "$T" ] || qa_skip "no output/h700/target"
cfg="$REPO/output/h700/.config"
for s in "$REPO"/package/nuubos/*/src/S[0-9][0-9]*; do
    n="$(basename "$s")"
    pkg="$(basename "$(dirname "$(dirname "$s")")" | tr 'a-z-' 'A-Z_')"
    grep -qx "BR2_PACKAGE_$pkg=y" "$cfg" || { qa_log "$n: package not in this build, skipped"; continue; }
    check "init script $n installed and executable" test -x "$T/etc/init.d/$n"
done
missing="$(comm -23 "$QA_ROOT/expect/cores.txt" <(ls "$T/usr/lib/libretro" | sort))"
extra="$(comm -13 "$QA_ROOT/expect/cores.txt" <(ls "$T/usr/lib/libretro" | sort))"
check "no libretro core missing${missing:+: $(echo $missing)}" test -z "$missing"
[ -n "$extra" ] && qa_log "new cores (update expect/cores.txt if intended): $(echo $extra)"
qa_done
