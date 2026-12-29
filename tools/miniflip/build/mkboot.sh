cd /w/build; cat linux-mini/arch/arm/boot/zImage $(find linux-mini -name '*miyoo-mini-plus.dtb' | head -1) > zdtb
mkimage -A arm -O linux -T kernel -C none -a 0x20008000 -e 0x20008000 -n nuubos-test -d zdtb uImage | tail -3
