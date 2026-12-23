#!/bin/sh
# Host test for nuubos-quick-menu-session at boot and nuubos-wl-output-watch:
# one Quick Menu, started only once Home is ready; a drm event without HDMI
# does not replace it, plugging and unplugging HDMI does.
# Run: sh package/nuubos/nuubos-quick-menu/tests/session-start.sh
HERE="$(cd "$(dirname "$0")" && pwd)"; REPO="$(cd "$HERE/../../../.." && pwd)"
T="$(mktemp -d)"; trap 'rm -rf "${T:?}"' EXIT
FAIL=0
ck() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "[FAIL] $1: $2, expected $3"; FAIL=1; fi; }
n() { wc -l < "$T/started" | tr -d ' '; }
mkdir -p "$T/run" "$T/bin" "$T/drm/card0-HDMI-A-1"; : > "$T/started"
printf '#!/bin/sh\necho x >> "%s/started"\n' "$T" > "$T/bin/qm"
printf '#!/bin/sh\nexit 1\n' > "$T/bin/pidof"; chmod +x "$T"/bin/*
S="$HERE/../src/nuubos-quick-menu-session"
export NUUBOS_RUN="$T/run" NUUBOS_QUICK_MENU="$T/bin/qm"
qms() { PATH="$T/bin:$PATH" sh "$S" "$1" >/dev/null 2>&1; }
qms start & sleep 0.3
qms restart; ck "a restart before Home is ready leaves it to the waiting start" "$(n)" 0
: > "$T/run/ui-ready"; wait
ck "Home ready: started once" "$(n)" 1
ck "waiter mark removed" "$(ls "$T/run" | grep -c waiter)" 0
qms start; ck "Home already ready: started at once" "$(n)" 2

W="$REPO/board/nuubos/common/rootfs-overlay/usr/bin/nuubos-wl-output-watch"
sed "s#/usr/bin/nuubos-wl-output-apply#$T/bin/apply#g; s#/usr/bin/wlr-randr#$T/bin/randr#g" "$W" > "$T/watch"
printf '#!/bin/sh\n[ -z "$1" ] && echo a >> "%s/applied"\nexit 0\n' "$T" > "$T/bin/apply"
printf '#!/bin/sh\necho "DPI-1 x"\n' > "$T/bin/randr"
cat > "$T/bin/udevadm" <<X
#!/bin/sh
ev() { echo "UDEV  [1.0] change   /devices/card0 (drm)"; sleep 0.3; cat "$T/applied" 2>/dev/null | wc -l >> "$T/counts"; }
ev
echo connected > "$T/drm/card0-HDMI-A-1/status"; ev; ev
echo disconnected > "$T/drm/card0-HDMI-A-1/status"; ev; ev
X
chmod +x "$T"/bin/*; echo disconnected > "$T/drm/card0-HDMI-A-1/status"
NUUBOS_DRM_SYS="$T/drm" PATH="$T/bin:$PATH" sh "$T/watch"
ck "applied: no HDMI, plugged, again with HDMI, unplugged, again without" "$(tr -d ' ' < "$T/counts" | tr '\n' ' ')" "0 1 2 3 3 "
exit $FAIL
