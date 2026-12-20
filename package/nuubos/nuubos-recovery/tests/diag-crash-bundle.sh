#!/bin/sh
# Host test for S04/S99 nuubos-diagnostics: a start after an unclean end of
# a diagnostic-mode start makes the support bundle and announces it, and
# the notice of a Restart / Power Off bundle comes even when diagnostic
# mode is over. Paths are rewritten into a temporary root.
# Run: sh package/nuubos/nuubos-recovery/tests/diag-crash-bundle.sh
HERE="$(cd "$(dirname "$0")" && pwd)"
T="$(mktemp -d)"
trap 'rm -rf "${T:?}"' EXIT
FAIL=0
ck() { if eval "$2"; then :; else echo "[FAIL] $1"; FAIL=1; fi; }

R="$T/r"
B="$R/bin"
mkdir -p "$B"
for s in S04nuubos-diagnostics S99nuubos-diagnostics; do
    sed -e "s#/state/#$R/state/#g" -e "s#/run/nuubos#$R/run/nuubos#g" \
        -e "s#/usr/bin/#$B/#g" -e "s#/usr/libexec/#$B/#g" \
        -e "s#/etc/init.d/#$B/#g" -e 's#sleep 5$#sleep 0#' \
        "$HERE/../src/$s" > "$T/$s"
done
cat > "$B/nuubos-diag" <<EOF
#!/bin/sh
[ "\$1" = bundle ] || exit 1
mkdir -p "$R/userdata/diagnostics"
ls "$R/state/diagnostics/unclean" > "$R/userdata/diagnostics/b.tar.gz"
echo "$R/userdata/diagnostics/b.tar.gz"
EOF
cat > "$B/nuubos-notifyctl" <<EOF
#!/bin/sh
echo "\$*" >> "$T/posted"
EOF
for s in nuubos-diag-persist nuubos-boot-stages S01syslogd S02klogd; do
    printf '#!/bin/sh\nexit 0\n' > "$B/$s"
done
chmod +x "$B"/*

boot()
{
    rm -f "$T/posted" "$R/run/nuubos/ui-ready"
    rm -rf "$R/run"
    mkdir -p "$R/run/nuubos"
    sh "$T/S04nuubos-diagnostics" start
    : > "$R/run/nuubos/ui-ready"
    sh "$T/S99nuubos-diagnostics" start
    i=0
    while [ "$i" -lt 50 ] && [ -f "$R/run/nuubos/diagnostics/crash-bundle" -o ! -f "$T/posted" ]; do
        sleep 0.1
        i=$((i + 1))
    done
}

mkdir -p "$R/state/diagnostics"

# First start ever, then a clean stop: no bundle, no notice.
boot
ck "first start: no notice" '[ ! -f "$T/posted" ]'
sh "$T/S04nuubos-diagnostics" stop

# Unclean end of a start outside diagnostic mode: record, but no bundle.
boot
sh "$T/S04nuubos-diagnostics" start >/dev/null
rm -rf "$R/run"; mkdir -p "$R/run/nuubos"
sh "$T/S04nuubos-diagnostics" start
ck "mode off: unclean record kept" '[ -n "$(ls "$R/state/diagnostics/unclean"/*.txt 2>/dev/null)" ]'
ck "mode off: no crash bundle" '[ ! -f "$R/run/nuubos/diagnostics/crash-bundle" ]'
sh "$T/S04nuubos-diagnostics" stop
rm -rf "$R/state/diagnostics/unclean"

# Unclean end of a diagnostic-mode start (its heartbeat is on STATE):
# the next start, with diagnostic mode over, makes and announces a bundle.
boot
mkdir -p "$R/state/diagnostics/persist"
echo beat > "$R/state/diagnostics/persist/heartbeat.log"
sleep 1
boot
ck "crash: bundle made" '[ -f "$R/userdata/diagnostics/b.tar.gz" ]'
ck "crash: bundle holds the unclean record" 'grep -q "heartbeat.log" "$R/userdata/diagnostics/b.tar.gz"'
ck "crash: bundle announced" 'grep -q "diagnostics.bundle.saved path=$R/userdata/diagnostics/b.tar.gz" "$T/posted"'
ck "crash: marker consumed" '[ ! -f "$R/run/nuubos/diagnostics/crash-bundle" ]'
rm -f "$R/userdata/diagnostics/b.tar.gz"
sh "$T/S04nuubos-diagnostics" stop
boot
ck "clean start after: no second bundle" '[ ! -f "$R/userdata/diagnostics/b.tar.gz" ] && [ ! -f "$T/posted" ]'
sh "$T/S04nuubos-diagnostics" stop

# The last diagnostic start's Power Off bundle: announced on a start that
# is no longer in diagnostic mode, once.
mkdir -p "$R/userdata/diagnostics"
: > "$R/userdata/diagnostics/p.tar.gz"
echo "$R/userdata/diagnostics/p.tar.gz" > "$R/state/diagnostics/last-bundle"
boot
ck "power off bundle announced with mode off" 'grep -q "path=$R/userdata/diagnostics/p.tar.gz" "$T/posted"'
ck "power off notice consumed" '[ ! -f "$R/state/diagnostics/last-bundle" ]'

[ "$FAIL" = 0 ] && echo "[PASS] diagnostics crash bundle"
exit "$FAIL"
