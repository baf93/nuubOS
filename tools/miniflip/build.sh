#!/bin/bash
# In the container: emulator, then the mainline kernel of the Mini Plus.
set -e
cd /w/build
mkdir -p qemu linux-mini
if [ ! -x qemu/qemu-system-arm ]; then
  (cd qemu && ../../src/qemu/configure --target-list=arm-softmmu --disable-docs --disable-werror && ninja -j3 qemu-system-arm)
fi
K="make -C /w/src/linux-mini ARCH=arm CROSS_COMPILE=arm-linux-gnueabihf- O=/w/build/linux-mini"
$K mstar_defconfig miyoo_mini_plus.config
$K olddefconfig
$K -j3 zImage dtbs
ls -la /w/build/linux-mini/arch/arm/boot/zImage; find /w/build/linux-mini -name '*miyoo*.dtb'
/w/build/qemu/qemu-system-arm -M help | grep -i miyoo
