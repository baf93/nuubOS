#!/bin/bash
# k74.sh [targets] : 7.4 for the Mini; keeps going, so that every error is seen at once
K="make -C /w/src/linux-74 ARCH=arm CROSS_COMPILE=arm-linux-gnueabihf- O=/w/build/linux-74"
mkdir -p /w/build/linux-74
if [ ! -f /w/build/linux-74/.config ]; then cp /w/build/mstar_defconfig /w/build/linux-74/.config; cat /w/build/miyoo_mini_plus.config /w/build/extra.config >> /w/build/linux-74/.config; $K olddefconfig 2>&1 | tail -3; fi
$K -k -j6 "${@:-zImage}" > /w/build/k74.log 2>&1; echo "make $?"
