#!/bin/sh
# Host test for /etc/init.d/rcK: who is told to end, in what order, and what
# is left alone. Run: sh package/nuubos/nuubos-recovery/tests/rck.sh
RCK="$(cd "$(dirname "$0")/../../../../board/nuubos/common/rootfs-overlay/etc/init.d" && pwd)/rcK"
T="$(mktemp -d)"; trap 'rm -rf "${T:?}"' EXIT
FAIL=0
ck() { if [ "$2" = "$3" ]; then :; else echo "[FAIL] $1: '$2' instead of '$3'"; FAIL=1; fi; }
new()
{
	rm -rf "${T:?}/proc" "$T/init" "$T/run" "$T/log"; mkdir -p "$T/proc" "$T/init" "$T/run"; : > "$T/log"; : > "$T/proc/mounts"
	echo reboot > "$T/run/shutdown-mode"
	prog 1 init; prog 2 kthreadd ''; prog 20 nuubos-audiod; prog 21 pipewire; prog 22 nuubos-audio-wa; prog 30 nuubos-emud; prog 31 nuubos-syncd
	echo "10.00 5.00" > "$T/proc/uptime"; prog 32 nuubos-libraryd
	prog 40 dropbear; prog 41 syncthing; prog 50 nuubui-home; prog 51 nuubos-splash
	for s in S01seedrng S04nuubos-diagnostics S04nuubos-dram-blob S04nuubos-userdata S05nuubos-storage S40network; do
		printf '#!/bin/sh\necho "%s $1" >> "%s"\n' "$s" "$T/log" > "$T/init/$s"; chmod +x "$T/init/$s"
	done
}
prog() { mkdir -p "$T/proc/$1"; echo "$2" > "$T/proc/$1/comm"; printf '%s' "${3-/bin/$2}" > "$T/proc/$1/cmdline"; }
go()
(
	export NUUBOS_PROC="$T/proc" NUUBOS_INITD="$T/init" NUUBOS_RUN="$T/run" NUUBOS_PLATFORM_BOOT="$T/platform-boot"
	kill() { SIG="$1"; shift; echo "$SIG $*" >> "$T/log"; for p; do [ "$SIG" = -TERM ] && [ "$p" = "$DEAF" ] || rm -rf "${T:?}/proc/$p"; done; }
	umount() { echo "umount $*" >> "$T/log"; }
	C=1000; sleep() { C=$((C + 2)); echo "${C%??}.${C#??} 5.00" > "$T/proc/uptime"; }
	sync() { echo sync >> "$T/log"; }
	end_now() { echo "end $1" >> "$T/log"; }
	. "$RCK"
)
has() { grep -c -x -- "$1" "$T/log"; }
line() { grep -n -x -- "$1" "$T/log" | cut -d: -f1; }
new; : > "$T/run/picture-held"; go
ck "first who has something to write" "$(sed -n 1p "$T/log")" "-TERM 30 31"
ck "then the rest, not the sound, the picture, init and the kernel" "$(sed -n 2p "$T/log")" "-TERM 32 40 41"
ck "the amplifier before the sound server" "$(grep TERM "$T/log" | tail -2 | tr '\n' ',')" "-TERM 20,-TERM 21 22,"
ck "the sound after the scripts" "$([ "$(line "-TERM 20")" -gt "$(line "S04nuubos-userdata stop")" ] && echo yes)" yes
ck "nobody killed" "$(grep -c KILL "$T/log")" 0
for s in S01seedrng S04nuubos-diagnostics S04nuubos-dram-blob S04nuubos-userdata S05nuubos-storage; do ck "$s" "$(has "$s stop")" 1; done
ck "nothing else" "$(has "S40network stop")" 0
ck "user view before USERDATA" "$([ "$(line "S05nuubos-storage stop")" -lt "$(line "S04nuubos-userdata stop")" ] && echo yes)" yes
ck "the end" "$(tail -3 "$T/log" | tr '\n' ',')" "sync,umount -a -r,end reboot,"
new; echo poweroff > "$T/run/shutdown-mode"; go; ck "power off" "$(tail -1 "$T/log")" "end poweroff"
ck "nobody keeps the picture: Home ends too" "$(has "-TERM 32 40 41 50")" 1
new; DEAF=41; go; DEAF=; ck "one that does not end" "$(has "-KILL 41")" 1
new; echo "/dev/x /state ext4 rw 0 0" > "$T/proc/mounts"; go; ck "STATE in use: init goes on" "$(grep -c '^end' "$T/log")" 0
new; rm "$T/run/shutdown-mode"; go; ck "not asked by us: init goes on" "$(grep -c '^end' "$T/log")" 0
# A platform that starts its next kernel itself.
printf '#!/bin/sh\necho "direct $1" >> "%s"\n[ ! -e "%s/no-$1" ]\n' "$T/log" "$T" > "$T/platform-boot"; chmod +x "$T/platform-boot"
new; go; ck "restart into the next kernel" "$(tail -5 "$T/log" | tr '\n' ',')" "direct load,sync,umount -a -r,direct go,end reboot,"
: > "$T/no-load"; new; go; ck "it cannot: the usual way" "$(tail -4 "$T/log" | tr '\n' ',')" "direct load,sync,umount -a -r,end reboot,"
new; echo poweroff > "$T/run/shutdown-mode"; go; ck "power off is not concerned" "$(grep -c direct "$T/log")" 0
[ "$FAIL" = 0 ] && echo "[PASS] rck"
exit "$FAIL"
