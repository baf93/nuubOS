# title: Final rootfs: our overrides of upstream files survive, every NEEDED library resolves
# level: nightly
# layer: I
# timeout: 120
# Regressions of the Buildroot 2026.11 bump (2026-12-05): reinstalled
# upstream packages brought back BlueZ's main.conf, /etc/ssh and
# S50lighttpd over our changes, eudev 3.2.15 renamed wlan0 to wlx<mac>
# (Wi-Fi dead), and mpv still linked the old libplacebo soname.
TAR="$REPO/output/h700/images/rootfs.tar"
[ -r "$TAR" ] || qa_skip "no output/h700/images/rootfs.tar"
list="$(tar -tf "$TAR")"
member() { tar -xOf "$TAR" "./$1" 2>/dev/null; }
bt_conf_ours() { member etc/bluetooth/main.conf | head -1 | grep -q '^# nuubOS BlueZ'; }
no_etc_ssh() { ! grep -q '^\./etc/ssh/' <<<"$list"; }
no_lighttpd_init() { ! grep -qx '\./etc/init\.d/S50lighttpd' <<<"$list"; }
net_names_kept() {
    grep -qx '\./etc/udev/rules\.d/80-net-name-slot\.rules' <<<"$list" &&
        ! member etc/udev/rules.d/80-net-name-slot.rules | grep -q 'NAME='
}
check "bluetooth main.conf is nuubOS's" bt_conf_ours
check "no /etc/ssh (Dropbear is the only SSH daemon)" no_etc_ssh
check "no lighttpd example init script" no_lighttpd_init
check "kernel interface names kept (80-net-name-slot.rules override)" net_names_kept
# Every file our packages install by name: Buildroot's locale purge took the
# compose table of the ports away (first 1.1.0-rc.1 image, 2026-12-29; on the
# test console it was there, copied by hand).
missing="$(python3 -I "$REPO/tests/qa/lib/installed.py" "$REPO" "$TAR" | paste -sd' ')"
check "every file our packages install is in the image${missing:+: $missing}" test -z "$missing"

# Every NEEDED library of the target ELFs exists (the Steam Link runtime
# and glibc gconv modules load theirs from their own folders). The ports'
# compat libraries and Xwayland's (usr/lib/nuubos/ports-compat, xwayland)
# load through their own search path: their ELFs may also find each other
# in their folder, a system ELF may not (but xkbcomp, in /usr/bin where
# Xwayland looks for it, runs with Xwayland's folder).
T="$REPO/output/h700/target"
RE="$REPO/output/h700/host/bin/aarch64-buildroot-linux-gnu-readelf"
OWN="usr/lib/nuubos/ports-compat usr/lib/nuubos/xwayland"
needed_missing() {  # needed_missing FIND-ROOT [EXTRA-DIR]
    local prune=()
    [ "$1" = . ] && prune=(-path ./usr/lib/nuubos/ports-compat -prune -o -path ./usr/lib/nuubos/xwayland -prune -o
        -path ./usr/bin/xkbcomp -prune -o -path ./usr/lib/jvm -prune -o)
    (cd "$T" && find "$1" -path ./usr/lib/steamlink-runtime -prune -o -path ./usr/lib/gconv -prune -o "${prune[@]}" \
            -type f \( -perm -u+x -o -name '*.so*' \) -print0 |
        xargs -0 "$RE" -d 2>/dev/null | sed -n 's/.*Shared library: \[\(.*\)\]/\1/p' | sort -u |
        while read -r l; do
            [ -e "lib/$l" ] || [ -e "usr/lib/$l" ] || { [ -n "${2:-}" ] && [ -e "$2/$l" ]; } || printf '%s ' "$l"
        done)
}
if [ -d "$T" ] && [ -x "$RE" ]; then
    missing="$(needed_missing .)"
    check "every NEEDED library present${missing:+: $missing}" test -z "$missing"
    # The J2ME Java runtime (usr/lib/jvm) loads its libraries from its own
    # folders ($ORIGIN): each one in the JRE or the system.
    if [ -d "$T/usr/lib/jvm" ]; then
        missing="$(cd "$T" && find usr/lib/jvm -type f \( -perm -u+x -o -name '*.so*' \) -print0 | xargs -0 "$RE" -d 2>/dev/null |
            sed -n 's/.*Shared library: \[\(.*\)\]/\1/p' | sort -u | while read -r l; do
                [ -e "lib/$l" ] || [ -e "usr/lib/$l" ] || [ -n "$(find usr/lib/jvm -name "$l" -print -quit)" ] || printf '%s ' "$l"
            done)"
        check "jvm: every NEEDED library in the Java runtime or the system${missing:+: $missing}" test -z "$missing"
    fi
    for d in $OWN; do
        [ -d "$T/$d" ] || continue
        missing="$(needed_missing "./$d" "$d")"
        if [ "${d##*/}" = xwayland ] && [ -e "$T/usr/bin/xkbcomp" ]; then
            for l in $("$RE" -d "$T/usr/bin/xkbcomp" | sed -n 's/.*Shared library: \[\(.*\)\]/\1/p'); do
                [ -e "$T/lib/$l" ] || [ -e "$T/usr/lib/$l" ] || [ -e "$T/$d/$l" ] || missing="$missing$l "
            done
        fi
        check "${d##*/}: every NEEDED library in its folder or the system${missing:+: $missing}" test -z "$missing"
    done
else
    qa_log "no target dir or readelf: NEEDED check skipped"
fi
qa_done
