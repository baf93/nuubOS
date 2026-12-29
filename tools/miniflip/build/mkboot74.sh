cd /w/build; cat linux-74/arch/arm/boot/zImage $(find linux-74 -name '*miyoo-mini-plus.dtb' | head -1) > zdtb74
mkimage -A arm -O linux -T kernel -C none -a 0x20008000 -e 0x20008000 -n nuubos-test -d zdtb74 uImage74 | tail -3
