#!/bin/sh
# Host test for nuubos-lifecycle-finalize with /sbin/reboot and /sbin/poweroff:
# whatever happens to the picture, the console restarts or powers off.
# Run: sh package/nuubos/nuubos-recovery/tests/lifecycle-finalize.sh
O="${OVERLAY:-$(cd "$(dirname "$0")/../../../../board/nuubos/common/rootfs-overlay" && pwd)}"
T="$(mktemp -d)"; trap 'rm -rf "${T:?}"' EXIT
FAIL=0
ck() { if [ "$2" = "$3" ]; then :; else echo "[FAIL] $1: '$2' instead of '$3'"; FAIL=1; fi; }
mkdir -p "$T/bin" "$T/sbin"
# The real scripts, with the stand-ins below in place of the system.
for s in usr/sbin/nuubos-lifecycle-finalize sbin/reboot sbin/poweroff; do
	sed -e "s,/run/nuubos,$T/run,g" -e "s,/state/,$T/state/,g" -e "s,/usr/bin/,$T/bin/,g" \
	    -e "s,/usr/sbin/,$T/sbin/,g" -e "s,/bin/busybox,$T/bin/busybox,g" -e "s,/proc/uptime,$T/uptime,g" "$O/$s" > "$T/sbin/${s##*/}"
	chmod +x "$T/sbin/${s##*/}"
done
prog() { { echo '#!/bin/sh'; cat; } > "$T/bin/$1"; chmod +x "$T/bin/$1"; }
prog busybox <<X
echo "busybox \$*" >> "$T/log"
X
# Every sleep counts and takes 0.02 s, looking for a process as much as COST
# (1/100 s); the picture comes after PICTURE sleeps.
prog tick <<X
t=\$((\$(cat "$T/t") + \$1)); echo "\$t" > "$T/t"; echo "\${t%??}.\${t#\${t%??}} 1.00" > "$T/uptime"
X
prog sleep <<X
n=\$((\$(cat "$T/n") + 1)); echo "\$n" > "$T/n"
tick 2
[ "\$n" = "\$(cat "$T/picture")" ] && : > "$T/run/leaving-shown"
exit 0
X
prog pidof <<X
tick "\$(cat "$T/cost")"
r=1; for p; do [ -e "$T/alive/\$p" ] && { echo 50; r=0; }; done; exit \$r
X
# labwc-stuck: a labwc that does not end.
prog killall <<X
echo "killall \$*" >> "$T/log"
[ -e "$T/alive/\$2" ] || exit 1
[ "\$1" = -9 ] && [ ! -e "$T/stuck" ] && rm "$T/alive/\$2"
exit 0
X
prog nuubos-ui-direct <<X
[ "\$1" = running ] && [ -e "$T/direct" ]
X
prog nuubos-splash <<X
echo "splash \$1" >> "$T/log"
[ ! -e "$T/no-splash" ]
X
prog sync </dev/null
new()
{
	rm -rf "${T:?}/run" "$T/state" "$T/alive" "$T/stuck" "$T/direct" "$T/no-splash"
	mkdir -p "$T/run" "$T/state/recovery" "$T/alive"
	: > "$T/log"; echo 0 > "$T/n"; echo 1000 > "$T/t"; echo "10.00 1.00" > "$T/uptime"; echo 0 > "$T/cost"; echo never > "$T/picture"
}
go() { PATH="$T/bin:$PATH" timeout 10 sh "$T/sbin/$1"; }
end() { tail -1 "$T/log"; }
waits() { cat "$T/n"; }
held() { [ -e "$T/run/picture-held" ] && echo yes || echo no; }
for m in reboot poweroff; do
	new; : > "$T/direct"; : > "$T/alive/nuubui-home"; echo 3 > "$T/picture"; go $m
	ck "$m, picture in time" "$(end)" "busybox $m"; ck "$m: held" "$(held)" yes
	ck "$m: no wait after it" "$(waits)" 4
	new; : > "$T/no-splash"; go $m
	ck "$m, no Home, no splash" "$(end)" "busybox $m"; ck "$m: 0.5 s at most" "$(waits)" 25
	# The rest is finalize alone: once is enough.
	[ $m = reboot ] || continue
	new; : > "$T/direct"; : > "$T/alive/nuubui-home"; echo 100 > "$T/picture"; go $m
	ck "$m, picture late" "$(end)" "busybox $m"; ck "$m: held, late" "$(held)" yes
	new; : > "$T/direct"; : > "$T/alive/nuubui-home"; : > "$T/no-splash"; go $m
	ck "$m, no picture and no splash" "$(end)" "busybox $m"; ck "$m: 3 s at most" "$(waits)" 150
	new; : > "$T/direct"; : > "$T/alive/nuubui-home"; echo 50 > "$T/cost"; : > "$T/no-splash"; go $m
	ck "$m, slow processor" "$(end)" "busybox $m"; ck "$m: 3 s on the clock" "$(waits)" 30
	new; : > "$T/direct"; : > "$T/alive/nuubui-home"; mkfifo "$T/run/ui-control"; go $m
	ck "$m, Home hangs" "$(end)" "busybox $m"; cat "$T/run/ui-control" >/dev/null
	new; : > "$T/alive/nuubos-quick-menu"; echo 60 > "$T/picture"; go $m
	ck "$m, over a game" "$(end)" "busybox $m"; ck "$m: waits for the Quick Menu" "$([ -e "$T/run/leaving-shown" ] && echo yes)" yes
	new; : > "$T/alive/labwc"; : > "$T/stuck"; echo 1 > "$T/picture"; go $m
	ck "$m, labwc does not end" "$(end)" "busybox $m"
done
[ "$FAIL" = 0 ] && echo "[PASS] lifecycle-finalize"
exit "$FAIL"
