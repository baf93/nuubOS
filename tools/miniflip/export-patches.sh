#!/bin/bash
# export-patches.sh DIR : the kernel port (index of src/linux-74 against plain 7.4) as ordered patches by area; checks that together they give the same tree
set -e; OUT=$(realpath -m "$1"); cd ~/nuubos-diag/miniflip/src/linux-74; git add -A .; mkdir -p "$OUT"; rm -f "$OUT"/[0-9][0-9][0-9][0-9]-*.patch
ALL=$(git diff --cached --name-only); n=0; left=$ALL
p() { # NAME SUBJECT REGEX
	f=$(grep -E "$3" <<< "$left" || true); [ "$f" ] || return 0; left=$(grep -vxF "$f" <<< "$left" || true); n=$((n + 1)); o=$(printf '%s/%04d-%s.patch' "$OUT" $n "$1")
	{ printf 'From: nuubOS Project <noreply@nuubos.invalid>\nSubject: [PATCH] %s\n\n%s\n\n' "$2" "SigmaStar SSD202D (Miyoo Mini Flip, Mini Plus). Partly from linux-chenxing's work (Daniel Palmer and others, GPL-2.0), brought to 7.4; docs/dev/miniflip.md."; xargs git diff --cached --no-renames -- <<< "$f"; } > "$o"
}
p mstar-headers "mstar: bindings and shared headers" '^include/'
p mstar-soc-bus-memory "mstar: bus, SoC, memory controller" '^drivers/(bus|soc|memory|nvmem|mfd|char)/'
p mstar-clocks "mstar: clocks and timer" '^drivers/(clk|clocksource)/'
p mstar-irq-gpio-pinctrl "mstar: interrupts, GPIO, pins" '^drivers/(irqchip|gpio|pinctrl)/'
p mstar-dma-mmc-spi-i2c "mstar: DMA, SD card, SPI, I2C" '^drivers/(dma|mmc|spi|i2c)/'
p mstar-power-adc-rtc-pwm "mstar: regulator, ADC, clock with alarm, PWM" '^drivers/(regulator|iio|rtc|pwm)/'
p mstar-usb "mstar: USB" '^drivers/(usb|phy)/|^include/linux/usb'
p mstar-display "mstar: display, panel, 2D engine" '^drivers/gpu/'
p mstar-audio "mstar: audio" '^sound/'
p mstar-sleep "mstar: suspend to RAM, second core" '^arch/arm/mach-mstar/'
p miyoo-mini-dts "ARM: dts: Miyoo Mini Flip and Mini Plus" '^arch/arm/boot/'
p mstar-watchdog "mstar: watchdog armed for the next kernel" '^drivers/watchdog/'
p mstar-rest "mstar: the rest" '.'
T=$(mktemp -d); git worktree add -q --detach "$T/w" HEAD; ( cd "$T/w"; for x in "$OUT"/0*.patch; do patch -s -p1 < "$x" || exit 1; done; git add -A . ) && a=$(cd "$T/w" && git write-tree) && b=$(git write-tree) && [ "$a" = "$b" ] && r="same tree" || r="NOT THE SAME TREE"
git worktree remove --force "$T/w"; rmdir "$T"; echo "$r"; ls -la "$OUT" | cut -c24-; [ "$r" = "same tree" ]
