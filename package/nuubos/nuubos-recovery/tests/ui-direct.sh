#!/bin/sh
# Host test for nuubos-ui-direct: nuubUI without labwc, and back to labwc.
# Run: sh package/nuubos/nuubos-recovery/tests/ui-direct.sh
HERE="$(cd "$(dirname "$0")" && pwd)"
DIRECT="$HERE/../src/nuubos-ui-direct"
T="$(mktemp -d)"
trap 'rm -rf "${T:?}"' EXIT
FAIL=0
ck() { if eval "$2"; then :; else echo "[FAIL] $1"; FAIL=1; fi; }

R="$T/r"
mkdir -p "$R/run/nuubos" "$R/state"
printf '#!/bin/sh\nexec sh "%s" "$@"\n' "$HERE/../src/nuubos-ui-supervisor" > "$T/sup"
printf '#!/bin/sh\necho x >> "%s"\n' "$T/night" > "$T/nightlight"
chmod +x "$T/sup" "$T/nightlight"
export NUUBOS_ROOT="$R" NUUBOS_UI_SUPERVISOR="$T/sup" NUUBOS_NIGHTLIGHT="$T/nightlight"
export NUUBOS_UI_BIN="$T/ui" NUUBOS_DIRECT_READY=1 NUUBOS_DIRECT_STEADY=1 T
TRIES="$R/state/recovery/ui-direct-tries"
HIST="$R/state/recovery/history.log"
direct() { sh "$DIRECT" "$@" 2>/dev/null; }
ui() { { echo '#!/bin/sh'; echo 'echo "$NUUBOS_UI_OUTPUT $NUUBOS_UI_WARM" >> "$T/runs"'; cat; } > "$T/ui"; chmod +x "$T/ui"; rm -f "$T/runs"; }
READY='echo ready > "$NUUBOS_ROOT/run/nuubos/ui-ready"'

ck "on unless switched off" 'direct wanted && [ "$(direct status | tr "\n" " ")" = "enabled=1 tries=0 " ]'
direct on
ck "on" 'direct wanted && [ "$(direct status | tr "\n" " ")" = "enabled=1 tries=0 " ]'
touch "$R/state/recovery/safe-mode"
ck "labwc in safe mode" '! direct wanted'
rm "$R/state/recovery/safe-mode"

# A good session, stopped in order.
ui <<EOU
[ -p "\$NUUBOS_ROOT/run/nuubos/ui-control" ] && touch "\$T/fifo"
$READY
exec sleep 60
EOU
sh "$DIRECT" run 2>/dev/null & P=$!
sleep 0.6
ck "a start counts as failed at first" '[ "$(cat "$TRIES")" = 1 ]'
ck "running" 'direct running'
ck "drawn on the display, with the caches" 'grep -qx "kms $R/state/cache/ui-warm" "$T/runs"'
ck "the control pipe is there" '[ -e "$T/fifo" ]'
sleep 1.4
ck "a steady Home clears the count" '[ ! -e "$TRIES" ]'
ck "night light started" '[ -s "$T/night" ]'
kill "$P"; wait "$P"; RC=$?
ck "an orderly stop does not start labwc" '[ "$RC" = 0 ] && ! direct running && [ ! -e "$HIST" ]'

# Home crashes once, then works: started again, no fallback.
ui <<EOU
[ -e "\$T/once" ] || { touch "\$T/once"; exit 7; }
$READY
exit 0
EOU
direct run; RC=$?
ck "one crash is not a fallback" '[ "$RC" = 0 ] && [ "$(wc -l < "$T/runs")" = 2 ] && [ ! -e "$TRIES" ]'
rm -f "$R/run/nuubos/ui-crashes"

# The display cannot be taken.
ui <<EOU
exit 78
EOU
W="$R/run/nuubos/wayland-runtime"; touch "$W/wayland-0" "$W/late-frames"
direct run; RC=$?
ck "no display: labwc at once" '[ "$RC" = 1 ] && [ "$(wc -l < "$T/runs")" = 1 ]'
ck "nothing of ours is left for its clients" '[ -z "$(ls "$W")" ]'
ck "tried again at the next boot" 'direct wanted'

# A crash loop: labwc, not safe mode; the second failure is the last.
ui <<EOU
$READY
exit 7
EOU
direct run; RC=$?
ck "crash loop: labwc after three" '[ "$RC" = 1 ] && [ "$(wc -l < "$T/runs")" = 3 ]'
ck "labwc starts with a clean slate" '[ ! -e "$R/state/recovery/safe-mode" ] && [ ! -e "$R/run/nuubos/ui-crashes" ] && [ ! -e "$R/run/nuubos/ui-ready" ]'
ck "two failures: labwc from now on" '! direct wanted'
ck "history says why" 'grep -q "ui-direct fallback=labwc reason=crash tries=2" "$HIST"'
direct on
ck "on tries again" 'direct wanted'

# Home never appears.
ui <<EOU
exec sleep 60
EOU
direct run; RC=$?
ck "no Home: labwc" '[ "$RC" = 1 ] && grep -q "reason=no-home tries=1" "$HIST"'
direct off
ck "off" '! direct wanted && [ ! -e "$TRIES" ]'

# The compressed program: used when it mounts and is not older than the plain one.
mkdir -p "$T/bin"
printf '#!/bin/sh\nfor d; do :; done; [ -e "$T/nomount" ] || { cp "$T/plain" "$d/nuubui-home"; }\n' > "$T/bin/mount"
printf '#!/bin/sh\n' > "$T/plain"; chmod +x "$T/bin/mount" "$T/plain"
bin() { PATH="$T/bin:$PATH" NUUBOS_UI_PLAIN="$T/plain" NUUBOS_UI_IMAGE="$T/img" direct binary; }
M="$R/run/nuubos/ui-image"
ck "no image: the plain program" '[ "$(bin)" = "$T/plain" ]'
echo x > "$T/img"; touch -d "1 hour ago" "$T/plain"
touch "$T/nomount"
ck "does not mount: the plain program" '[ "$(bin)" = "$T/plain" ]'
rm "$T/nomount"
ck "mounted: the compressed one" '[ "$(bin)" = "$M/nuubui-home" ]'
touch -d "1 hour" "$T/plain"
ck "a newer plain one (a deploy) wins" '[ "$(bin)" = "$T/plain" ]'

[ "$FAIL" = 0 ] && echo "[PASS] ui-direct"
exit "$FAIL"
