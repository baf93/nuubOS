#!/bin/sh
set -eu

TARGET_DIR="$1"

# The kernel as LZ4 (frame format with the content size, what U-Boot's
# booti unpacks): half the bytes to read from the card, unpacked with word
# copies (U-Boot 0012) where booti leaves it (0011). CubeXX 2026-12-22: the
# part after the DRAM init 1.56 -> 1.20 s (docs/dev/platform.md).
if [ -f "$TARGET_DIR/boot/Image" ]; then
    "${HOST_DIR:?}/bin/lz4" -9 -f -q --content-size "$TARGET_DIR/boot/Image" "$TARGET_DIR/boot/Image.lz4"
    rm -f "$TARGET_DIR/boot/Image"
fi

# nuubUI compressed, for nuubos-ui-direct (docs/dev/minimal-stack.md "Boot
# order"): 25 MB become ~13, of which a start reads ahead what it needs.
if [ -f "$TARGET_DIR/usr/bin/nuubui-home" ]; then
    mkdir -p "$TARGET_DIR/usr/lib/nuubos"
    EXTERNAL="${BR2_EXTERNAL_NUUBOS_PATH:?}"
    "${HOST_DIR:?}/bin/python3" "$EXTERNAL/board/nuubos/common/home-image.py" "${HOST_DIR:?}/bin/mkfs.erofs" \
        "$TARGET_DIR" "$EXTERNAL/package/nuubos/nuubui-home/src/order.ld"
fi
INITTAB="$TARGET_DIR/etc/inittab"

#
# nuubOS SYSTEM carries no persistent per-device/user state by policy.
#
# During development the filesystem may remain writable, but persistent
# configuration belongs in STATE and must never be embedded in SYSTEM.
#

mkdir -p \
    "$TARGET_DIR/etc/network" \
    "$TARGET_DIR/etc/wpa_supplicant" \
    "$TARGET_DIR/root/.ssh"

chmod 700 "$TARGET_DIR/root/.ssh"

#
# Production-safe networking baseline.
# Wi-Fi is enabled only after STATE has been provisioned.
#
cat > "$TARGET_DIR/etc/network/interfaces" <<'NETWORK_EOF'
auto lo
iface lo inet loopback
NETWORK_EOF

#
# Never ship credentials or user authorization in SYSTEM.
#
rm -f \
    "$TARGET_DIR/etc/wpa_supplicant/wpa_supplicant.conf" \
    "$TARGET_DIR/root/.ssh/authorized_keys" \
    "$TARGET_DIR/run/resolv.conf"

#
# Files of removed features: an incremental build never deletes what an
# older package version installed in TARGET_DIR (found before the first
# nightly, 2026-10-16). Per-profile backup (removed 2026-10-12, console
# backup replaces it), lifecycle-display (screensaver, removed 2026-10-10),
# Home's image in its first format, start and shutdown sounds (2026-12-26).
rm -f \
    "$TARGET_DIR/usr/bin/nuubos-backupctl" \
    "$TARGET_DIR/usr/share/nuubos/jobs/backup-user.job" \
    "$TARGET_DIR/usr/share/nuubos/jobs/restore-user.job" \
    "$TARGET_DIR/usr/lib/nuubos/lifecycle-display" \
    "$TARGET_DIR/usr/lib/nuubos/nuubui-home.sqfs" \
    "$TARGET_DIR/usr/share/nuubos/audio/system/boot.wav" \
    "$TARGET_DIR/usr/share/nuubos/audio/system/poweroff.wav" \
    "$TARGET_DIR/usr/share/nuubos/audio/system/restart.wav"
# PPSSPP 2 has no tables of its own any more.
rm -rf "$TARGET_DIR/usr/share/nuubos/emulation/system/PPSSPP/vfpu"
# What the Vulkan headers bring for people who generate code from them (13 MB);
# the drivers' icd.d beside it stays.
rm -rf "$TARGET_DIR/usr/share/vulkan/registry"

#
# Modules of earlier kernel versions stay in TARGET_DIR after a kernel bump
# (2026-10-20: 7.2.8 and 7.3.0-rc7 next to 7.3.0, 24 MB): keep only the
# release of the kernel this build configures.
if [ -n "${BR2_CONFIG:-}" ] && [ -n "${BUILD_DIR:-}" ]; then
    KVER="$(sed -n 's/^BR2_LINUX_KERNEL_CUSTOM_VERSION_VALUE="\(.*\)"$/\1/p' "$BR2_CONFIG")"
    KREL="$(cat "$BUILD_DIR/linux-$KVER/include/config/kernel.release" 2>/dev/null)"
    if [ -n "$KREL" ] && [ -d "$TARGET_DIR/lib/modules/$KREL" ]; then
        for d in "$TARGET_DIR"/lib/modules/*; do
            [ "${d##*/}" = "$KREL" ] || rm -rf "$d"
        done
    fi
fi

#
# Product release boot keeps tty1 free of getty output.
if [ -f "$INITTAB" ]; then
    sed -i '/^tty1::respawn:/d' "$INITTAB"
    # Home before everything else (package/nuubos/nuubos-recovery/src/first.c).
    grep -q nuubos-first "$INITTAB" ||
        sed -i '0,/^::sysinit:/s||::sysinit:/usr/sbin/nuubos-first\n::sysinit:|' "$INITTAB"
fi

echo "nuubOS rootfs configured with persistent state externalized"

#
# Product identity (EPIC-048 update checks, EPIC-051/052 build identifiers).
#
NUUBOS_TOP="${BR2_EXTERNAL_NUUBOS_PATH:-$(dirname "$0")/../../..}"
# Version (docs/technical/releasing.md): `VERSION` holds the release in
# preparation, X.Y.Z or X.Y.Z-rc.N; the image's channel (installed by
# nuubos-update) decides the published form: stable X.Y.Z, rc X.Y.Z-rc.N,
# nightly X.Y.Z-nightly.YYYYMMDD (UTC date of this build).
NUUBOS_SERIAL="$(date +%s)"
NUUBOS_CHANNEL="$(cat "$TARGET_DIR/usr/share/nuubos/release-channel" 2>/dev/null || echo nightly)"
NUUBOS_BASE="$(tr -d ' \n' < "$NUUBOS_TOP/VERSION")"
case "$NUUBOS_CHANNEL:$NUUBOS_BASE" in
    stable:[0-9]*.[0-9]*.[0-9]*-*|rc:[0-9]*.[0-9]*.[0-9]*-rc.*-*)
        echo "VERSION $NUUBOS_BASE does not fit the $NUUBOS_CHANNEL channel" >&2; exit 1 ;;
    stable:[0-9]*.[0-9]*.[0-9]*) NUUBOS_VERSION="$NUUBOS_BASE" ;;
    rc:[0-9]*.[0-9]*.[0-9]*-rc.[1-9]*) NUUBOS_VERSION="$NUUBOS_BASE" ;;
    nightly:[0-9]*.[0-9]*.[0-9]*)
        NUUBOS_VERSION="${NUUBOS_BASE%%-*}-nightly.$(date -u -d "@$NUUBOS_SERIAL" +%Y%m%d)" ;;
    *) echo "VERSION $NUUBOS_BASE does not fit the $NUUBOS_CHANNEL channel" >&2; exit 1 ;;
esac
NUUBOS_BUILD="$(git -C "$NUUBOS_TOP" describe --always --dirty --abbrev=12 2>/dev/null || echo unknown)"
NUUBOS_CODENAME="$(tr -d ' \n' < "$NUUBOS_TOP/CODENAME")"
NUUBOS_LABEL="$("$NUUBOS_TOP/scripts/version-label.sh" "$NUUBOS_VERSION" "$NUUBOS_CODENAME")" || exit 1
# Buildroot's /etc/os-release is a link to /usr/lib/os-release: replace both.
rm -f "$TARGET_DIR/etc/os-release" "$TARGET_DIR/usr/lib/os-release"
cat > "$TARGET_DIR/etc/os-release" <<OS_RELEASE_EOF
NAME="nuubOS"
ID=nuubos
VERSION_ID=$NUUBOS_VERSION
VERSION_CODENAME=$(printf '%s' "$NUUBOS_CODENAME" | tr A-Z a-z)
BUILD_ID=$NUUBOS_BUILD
PRETTY_NAME="nuubOS $NUUBOS_VERSION"
HOME_URL="https://github.com/nuubos/nuubOS"
OS_RELEASE_EOF
ln -s ../../etc/os-release "$TARGET_DIR/usr/lib/os-release"
mkdir -p "$TARGET_DIR/usr/share/nuubos"
printf '%s\n' "$NUUBOS_BUILD" > "$TARGET_DIR/usr/share/nuubos/build-id"
printf '%s\n' "$NUUBOS_LABEL" > "$TARGET_DIR/usr/share/nuubos/version-label"
# OTA order (EPIC-048): a release is offered only above the running serial.
echo "$NUUBOS_SERIAL" > "$TARGET_DIR/usr/share/nuubos/build-serial"
# The bootloader (SPL + TF-A + U-Boot, one image for every H700 board) goes
# with the system: an OTA-installed slot writes it to SD1 once it has
# proven itself (nuubos-update-apply confirm), so firmware changes such as
# deep sleep reach updated consoles too.
if [ -f "$BINARIES_DIR/u-boot-sunxi-with-spl.bin" ]; then
    install -D -m 0644 "$BINARIES_DIR/u-boot-sunxi-with-spl.bin" \
        "$TARGET_DIR/usr/share/nuubos/bootloader/u-boot-sunxi-with-spl.bin"
fi
# udev's hardware database without the vendor/model name lists (PCI, USB,
# OUI, ACPI, Bluetooth, FireWire: ~93% of it, ID_*_FROM_DATABASE names that
# nothing in nuubOS reads). udevd reads hwdb.bin in full while the boot
# waits for it (9.7 MB -> 0.2 MB; docs/dev/platform.md "Boot time"); the
# input, sensor and autosuspend entries stay.
# eudev 3.3 also installs them in /lib/udev/hwdb.d, and the database is
# built from both: they went back to 11.7 MB, 8.8 MB of it read at every
# boot (2026-12-22).
if [ -x "$HOST_DIR/bin/udevadm" ]; then
    for HWDB_D in "$TARGET_DIR/etc/udev/hwdb.d" "$TARGET_DIR/lib/udev/hwdb.d" \
        "$TARGET_DIR/usr/lib/udev/hwdb.d"; do
        [ -d "$HWDB_D" ] || continue
        rm -f "$HWDB_D/20-OUI.hwdb" \
            "$HWDB_D/20-pci-vendor-model.hwdb" \
            "$HWDB_D/20-usb-vendor-model.hwdb" \
            "$HWDB_D/20-acpi-vendor.hwdb" \
            "$HWDB_D/20-bluetooth-vendor-product.hwdb" \
            "$HWDB_D/80-ieee1394-unit-function.hwdb"
    done
    "$HOST_DIR/bin/udevadm" hwdb --update --usr --root "$TARGET_DIR"
fi
# Buildroot's S10udevd polls udevd's control socket in 0.1 s steps (~0.3 s
# at boot): poll in 0.02 s steps.
if [ -f "$TARGET_DIR/etc/init.d/S10udevd" ]; then
    sed -i 's/^\t\tsleep 0\.1$/\t\tsleep 0.02/' "$TARGET_DIR/etc/init.d/S10udevd"
fi
