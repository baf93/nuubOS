#!/bin/bash
# mk.sh : in the container; static busybox for ARM + the kernel options of the small system
set -e
cd /w/rootfs/src/busybox-1.38.0; [ -f .config ] || { make ARCH=arm defconfig >/dev/null; sed -i 's/# CONFIG_STATIC is not set/CONFIG_STATIC=y/; s/^CONFIG_TC=y/# CONFIG_TC is not set/; s/^CONFIG_SHA1_HWACCEL=y/# CONFIG_SHA1_HWACCEL is not set/; s/^CONFIG_SHA256_HWACCEL=y/# CONFIG_SHA256_HWACCEL is not set/' .config; yes "" | make ARCH=arm oldconfig >/dev/null 2>&1 || true; }
make -j6 ARCH=arm CROSS_COMPILE=arm-linux-gnueabihf- busybox > /w/rootfs/bb.log 2>&1 || { grep -E "error|undefined" /w/rootfs/bb.log | head; exit 1; }
ls -l busybox
cat /w/build/extra2.config >> /w/build/linux-74/.config
make -s -C /w/src/linux-74 ARCH=arm CROSS_COMPILE=arm-linux-gnueabihf- O=/w/build/linux-74 olddefconfig 2>&1 | grep -v override || true
grep -E "^CONFIG_(ZRAM|SWAP|OVERLAY_FS|MAGIC_SYSRQ)=" /w/build/linux-74/.config
