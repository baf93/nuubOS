# Which system starts, and its kernel: for start.sh (stock system) and for
# platform-boot (nuubOS's own restart). What the H700's U-Boot does
# (uboot.fragment, CONFIG_BOOTCOMMAND): nuubos-slot.cfg names the good system,
# the one on trial and the tries left; each start of the trial spends one,
# written before the start, and one that cannot be written starts the good one.
# C = the card's first partition, B = busybox (may be empty), CONSOLE = the
# console's name in the device trees' names.

# Sets GOOD, TRY, TRIES and FIRST.
slot_choose()
{
	GOOD=a TRY=none TRIES=0
	while IFS='=' read -r K V; do
		case "$K=$V" in
			nuubos_slot=[ab]) GOOD=$V ;;
			nuubos_try=[ab]) TRY=$V ;;
			nuubos_tries=[0-9]) TRIES=$V ;;
		esac
	done 2>/dev/null < "$C/nuubos-slot.cfg"
	FIRST=$GOOD
	[ "$TRY" != none ] || return 0
	if [ "$TRIES" -gt 0 ]; then
		TRIES=$((TRIES - 1)) FIRST=$TRY
	else
		TRY=none
	fi
	printf 'nuubos_slot=%s\nnuubos_try=%s\nnuubos_tries=%s\n' "$GOOD" "$TRY" "$TRIES" > "$C/nuubos-slot.tmp" &&
		$B mv -f "$C/nuubos-slot.tmp" "$C/nuubos-slot.cfg" && $B sync || FIRST=$GOOD
} 2>/dev/null

# slot_kernel SLOT TO: its kernel with this console's device tree behind it.
slot_kernel()
{
	[ -s "$C/nuubos/$1/zImage" ] || return 1
	$B cat "$C/nuubos/$1/zImage" "$C/nuubos/$1"/*-"$CONSOLE.dtb" > "$2" 2>/dev/null
}

# The partitions of partitions.sh.
slot_cmdline()
{
	[ "$1" = b ] && P=5 || P=2
	echo "root=/dev/mmcblk0p$P nuubos.slot=$1 $($B cat "$C/nuubos/cmdline")"
}
