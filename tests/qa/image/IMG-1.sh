# title: Image identity: version, build id, update channel fit the level
# level: nightly
# layer: I
# timeout: 30
T="$REPO/output/h700/target"
[ -d "$T" ] || qa_skip "no output/h700/target"
ver="$(sed -n 's/^VERSION_ID=//p' "$T/etc/os-release")"
ch="$(cat "$T/usr/share/nuubos/release-channel" 2>/dev/null)"
qa_log "version $ver, channel $ch, build $(cat "$T/usr/share/nuubos/build-id" 2>/dev/null)"
case "$LEVEL" in
    nightly) want=nightly; pat='-nightly\.[0-9]{8}$' ;;
    rc) want=rc; pat='-rc\.[0-9]+$' ;;
    stable) want=stable; pat='^[0-9]+\.[0-9]+\.[0-9]+$' ;;
esac
check "version $ver looks like a $LEVEL version" grep -qE -- "$pat" <<<"$ver"
check "default update channel is $want (got $ch)" test "$ch" = "$want"
label="$(cat "$T/usr/share/nuubos/version-label" 2>/dev/null)"
check "the console shows $label" test "$label" = "$("$REPO/scripts/version-label.sh" "$ver" "$(cat "$REPO/CODENAME")")"
[ -n "${QA_EXPECT_VERSION:-}" ] && check "version is $QA_EXPECT_VERSION" test "$ver" = "$QA_EXPECT_VERSION"
img="$REPO/output/h700/images/nuubOS-anbernic-h700.img"
check "image newer than the rootfs tree it was made from" test "$img" -nt "$T/usr/share/nuubos/build-id"
qa_done
