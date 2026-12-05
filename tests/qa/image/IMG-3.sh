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

# Every NEEDED library of the target ELFs exists (the Steam Link runtime
# and glibc gconv modules load theirs from their own folders).
T="$REPO/output/h700/target"
RE="$REPO/output/h700/host/bin/aarch64-buildroot-linux-gnu-readelf"
if [ -d "$T" ] && [ -x "$RE" ]; then
    missing="$(cd "$T" && find . -path ./usr/lib/steamlink-runtime -prune -o -path ./usr/lib/gconv -prune -o \
            -type f \( -perm -u+x -o -name '*.so*' \) -print0 |
        xargs -0 "$RE" -d 2>/dev/null | sed -n 's/.*Shared library: \[\(.*\)\]/\1/p' | sort -u |
        while read -r l; do
            [ -e "lib/$l" ] || [ -e "usr/lib/$l" ] || printf '%s ' "$l"
        done)"
    check "every NEEDED library present${missing:+: $missing}" test -z "$missing"
else
    qa_log "no target dir or readelf: NEEDED check skipped"
fi
qa_done
