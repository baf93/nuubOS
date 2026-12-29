#!/bin/sh
# Host test: the start from the card's first partition (start.sh, slot.sh in
# board/nuubos/platform/miniflip, usr/share/nuubos/card) and nuubOS's side of it (platform-boot,
# called by nuubos-update-apply and rcK).
# Run: sh package/nuubos/nuubos-kexec/tests/card-start.sh
N="$(cd "$(dirname "$0")/../../../.." && pwd)"; P="$N/board/nuubos/platform/miniflip"; PB="$P/rootfs-overlay/usr/lib/nuubos/platform-boot"
T="$(mktemp -d)"; trap 'rm -rf "${T:?}"' EXIT; FAIL=0
ck() { if [ "$2" = "$3" ]; then echo "[ok] $1"; else echo "[FAIL] $1: '$2' instead of '$3'"; FAIL=1; fi; }
R="$T/r"; C="$R/mnt/SDCARD"
new() # SCREEN MENU(1 = not pressed)
{
	set -- "$1" "$2" "0x0$2"; [ "$2" ] || set -- "$1" "" ""
	rm -rf "${R:?}"; mkdir -p "$C/nuubos/a" "$C/nuubos/b" "$R/sbin" "$R/dev" "$R/sys/devices/system/cpu/cpu0/cpufreq"
	cp "$P/rootfs-overlay/usr/share/nuubos/card/nuubos/"* "$C/nuubos/"; rm -f "$C/nuubos/nbjump.ko"; : > "$T/log"
	for s in a b; do echo "kernel-$s" > "$C/nuubos/$s/zImage"; for c in flip plus; do echo "dtb-$s-$c" > "$C/nuubos/$s/x-miyoo-mini-$c.dtb"; done; done
	{ head -c $((95 * 4096)) /dev/zero; printf 'crc_a=1\0dispout=%s\0b=2\0' "$1"; head -c 4000 /dev/zero; } > "$R/dev/mtdblock0"
	cat > "$C/nuubos/busybox" <<B
#!/bin/sh
case "\$1" in devmem) [ "\$2 \$3" = "0x1f207830 8" ] && echo "$3" ;; reboot) echo "reboot \$2" >> "$T/log" ;; mount|dmesg|sync) ;; *) exec "\$@" ;; esac
B
	# A kernel whose text has "bad" in it is refused.
	cat > "$R/sbin/insmod" <<B
#!/bin/sh
i="\${2#image=}"; tr '\n' ' ' < "\$i" >> "$T/log"; echo "\$3 \$4" >> "$T/log"; ! grep -q bad "\$i"
B
	chmod +x "$C/nuubos/busybox" "$R/sbin/insmod"
}
go() { : > "$T/log"; NUUBOS_TEST="$R" sh "$C/nuubos/start.sh" 2>"$T/err"; tail -1 "$T/log"; }
cfg() { printf 'nuubos_slot=%s\nnuubos_try=%s\nnuubos_tries=%s\n' "$1" "$2" "$3" > "$C/nuubos-slot.cfg"; }
is() { tr '\n' ' ' < "$C/nuubos-slot.cfg"; }
jumped() { sed -n "s/^kernel-\(.\) dtb-\(.\)-\([a-z]*\) .*/\1\2 \3/p" "$T/log" | tail -1; }

new LCD752560 1; ck "starts" "$(go)" "reboot -f"; ck "slot A without a slot file, the Flip's device tree" "$(jumped)" "aa flip"
ck "root and slot" "$(grep -o 'root=[^ ]* nuubos.slot=[^ ]*' "$T/log")" "root=/dev/mmcblk0p2 nuubos.slot=a"
ck "init and watchdog" "$(grep -c 'init=/usr/sbin/nuubos-first wdt=120$' "$T/log")" 1
ck "counted" "$(cat "$C/nuubos/tries")" 1; ck "clock for the next kernel" "$(cat "$R/sys/devices/system/cpu/cpu0/cpufreq/scaling_max_freq")" 1000000
go >/dev/null; ck "twice" "$(cat "$C/nuubos/tries")" 2
ck "then the stock system" "$(go)" ""; ck "which clears the count" "$([ -e "$C/nuubos/tries" ] && echo there)" ""
ck "and says why" "$(grep -c '2 starts failed: stock system' "$C/nuubos/start.log")" 1
new LCD752560 0; ck "MENU held" "$(go)" ""; ck "MENU held: said" "$(grep -c "MENU held" "$C/nuubos/start.log")" 1
new LCD752560 ""; ck "MENU cannot be read: starts" "$(go)" "reboot -f"
new K101_IM2BVL 1; go >/dev/null; ck "the Plus's device tree" "$(jumped)" "aa plus"
new OTHER 1; ck "another console: nothing" "$(go)" ""
new LCD752560 1; cfg b none 0; go >/dev/null; ck "slot B" "$(jumped)" "bb flip"; ck "its root" "$(grep -c 'root=/dev/mmcblk0p5 nuubos.slot=b' "$T/log")" 1
new LCD752560 1; cfg a b 3; go >/dev/null; ck "trial" "$(jumped)" "bb flip"; ck "a try spent" "$(is)" "nuubos_slot=a nuubos_try=b nuubos_tries=2 "
ck "no failed start counted" "$([ -e "$C/nuubos/tries" ] && echo there)" ""
go >/dev/null; go >/dev/null; ck "last try" "$(jumped) $(is)" "bb flip nuubos_slot=a nuubos_try=b nuubos_tries=0 "
go >/dev/null; ck "back on the good one" "$(jumped) $(is)" "aa flip nuubos_slot=a nuubos_try=none nuubos_tries=0 "
new LCD752560 1; cfg a b 3; echo bad > "$C/nuubos/b/zImage"; ck "trial refused" "$(go)" "reboot -f"; ck "the good one instead" "$(jumped)" "aa flip"
new LCD752560 1; echo bad > "$C/nuubos/a/zImage"; rm "$C/nuubos/b/zImage"; go >/dev/null; ck "no system at all" "$(grep -c reboot "$T/log")" 0; ck "nothing counted" "$([ -e "$C/nuubos/tries" ] && echo there)" ""
new LCD752560 1; echo 'rm -rf x=$(touch /tmp/no)' > "$C/nuubos-slot.cfg"; go >/dev/null; ck "a damaged slot file" "$(jumped)" "aa flip"

# nuubOS's side.
cat > "$T/kexec" <<B
#!/bin/sh
[ "\$1" = go ] && { echo go >> "$T/log"; exit 1; }
tr '\n' ' ' < "\$1" >> "$T/log"; echo "\$2" >> "$T/log"
B
chmod +x "$T/kexec"
export NUUBOS_KEXEC="$T/kexec" NUUBOS_ROOT="$R" NUUBOS_TEST_BOOTPART="$C" NUUBOS_PARTITIONS="$N/board/nuubos/common/rootfs-overlay/usr/lib/nuubos/partitions.sh"
side() { new LCD752560 1; mkdir -p "$R/run/nuubos" "$R/proc/device-tree" "$R/sys/devices/system/cpu/cpufreq/policy0" "$R/usr/share/nuubos/card/nuubos" "$R/usr/share/nuubos/card/boot"; printf 'miyoo,miyoo-mini-flip\0mstar,infinity2m\0' > "$R/proc/device-tree/compatible"; echo 1 > "$C/nuubos/tries"; }
side; cp "$C/nuubos/"*.sh "$R/usr/share/nuubos/card/nuubos/"; echo newer > "$R/usr/share/nuubos/card/nuubos/nbjump.ko"; echo hook > "$R/usr/share/nuubos/card/boot/nuubos.ko"
sh "$PB" confirm; ck "confirm" "$?" 0; ck "the start counts" "$([ -e "$C/nuubos/tries" ] && echo there)" ""
ck "newer start files" "$(cat "$C/nuubos/nbjump.ko" "$C/boot/nuubos.ko" | tr '\n' ' ')" "newer hook "
side; echo x > "$R/usr/share/nuubos/card/nuubos/nbjump.ko"; sh "$PB" up; ck "safe mode: the start counts, no files" "$([ -e "$C/nuubos/tries" ] && echo there)$([ -e "$C/nuubos/nbjump.ko" ] && echo there)" ""
side; mkdir -p "$T/sys/boot"; echo kernel-n > "$T/sys/boot/zImage"; echo dtb-n-flip > "$T/sys/boot/x-miyoo-mini-flip.dtb"; sh "$PB" slot "$T/sys" b
ck "a new system's kernel" "$? $(cat "$C/nuubos/b/zImage" "$C/nuubos/b/x-miyoo-mini-flip.dtb" "$C/nuubos/a/zImage" | tr '\n' ' ')" "0 kernel-n dtb-n-flip kernel-a "
rm "$T/sys/boot/zImage"; sh "$PB" slot "$T/sys" b 2>/dev/null; ck "a system without a kernel" "$?" 1
side; cfg a b 2; sh "$PB" load; ck "restart into the trial" "$? $(jumped) $(is)" "0 bb flip nuubos_slot=a nuubos_try=b nuubos_tries=1 "
ck "no copy left, clock" "$(ls "$R/run/nuubos") $(cat "$R/sys/devices/system/cpu/cpufreq/policy0/scaling_max_freq")" " 1000000"
side; rm "$C/nuubos/a/zImage"; sh "$PB" load; ck "no kernel: the usual way" "$([ "$?" != 0 ] && echo no)" no
[ "$FAIL" = 0 ] && echo "[PASS] card-start"
exit "$FAIL"
