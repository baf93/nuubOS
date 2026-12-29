#!/usr/bin/env bash
# nuubOS QA runner (docs/dev/qa.md).
#
#   tests/qa/run.sh --level nightly|rc|stable [--target root@IP]
#                   [--profile rg40xx-v|rgcubexx|rg35xx-pro]
#                   [--only ID[,ID...]] [--list] [--host-only] [--device-only]
#
# Environment: NUUBOS_QA_SSH (ssh command or wrapper), NUUBOS_QA_TARGET,
# NUUBOS_QA_PROFILE, NUUBOS_QA_USER (id of a profile called QA that stays on
# the console: used instead of a temporary one).
set -uo pipefail
# Decimals with a point for sort and awk, whatever this PC's language is.
export LC_ALL=C.UTF-8

QA_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$QA_ROOT/../.." && pwd)"
LEVEL=""
QA_PROFILE="${NUUBOS_QA_PROFILE:-rg40xx-v}"
QA_TARGET="${NUUBOS_QA_TARGET:-}"
ONLY=""
LIST=0
SCOPE="all"

usage() { sed -n '2,10p' "$0" | sed 's/^# \{0,1\}//'; }

while (($#)); do
    case "$1" in
        --level) LEVEL="$2"; shift 2 ;;
        --target) QA_TARGET="$2"; shift 2 ;;
        --profile) QA_PROFILE="$2"; shift 2 ;;
        --only) ONLY=",$2,"; shift 2 ;;
        --list) LIST=1; shift ;;
        --host-only) SCOPE="host"; shift ;;
        --device-only) SCOPE="device"; shift ;;
        -h|--help) usage; exit 0 ;;
        *) echo "unknown argument: $1" >&2; usage >&2; exit 2 ;;
    esac
done

case "$LEVEL" in
    nightly) LEVEL_N=1 ;; rc) LEVEL_N=2 ;; stable) LEVEL_N=3 ;;
    *) echo "--level nightly|rc|stable is required" >&2; exit 2 ;;
esac

PROFILE_FILE="$QA_ROOT/profiles/$QA_PROFILE.conf"
[ -f "$PROFILE_FILE" ] || { echo "no profile $PROFILE_FILE" >&2; exit 2; }
# shellcheck disable=SC1090
source "$PROFILE_FILE"
QA_TARGET="${QA_TARGET:-$QA_DEFAULT_TARGET}"

header() { sed -n "s/^# $2: *//p" "$1" | head -n1; }
level_n() { case "$1" in nightly) echo 1 ;; rc) echo 2 ;; stable) echo 3 ;; *) echo 9 ;; esac; }

# Tests: tests/qa/<area>/<ID>.sh, ordered by area order then file name.
mapfile -t ALL < <(cd "$QA_ROOT" && for a in image host boot net web ota emu ui power other final; do
    [ -d "$a" ] && ls "$a"/*.sh 2>/dev/null; done)
SELECTED=()
for t in "${ALL[@]}"; do
    id="$(basename "$t" .sh)"
    lv="$(level_n "$(header "$QA_ROOT/$t" level)")"
    layer="$(header "$QA_ROOT/$t" layer)"
    if [ -n "$ONLY" ]; then
        case "$ONLY" in *",$id,"*) ;; *) continue ;; esac
    else
        [ "$lv" -le "$LEVEL_N" ] || continue
    fi
    case "$SCOPE:$layer" in host:D|host:U|device:H|device:I) continue ;; esac
    SELECTED+=("$t")
done

if [ "$LIST" = 1 ]; then
    for t in "${SELECTED[@]}"; do
        printf '%-8s %-8s %-2s %s\n' "$(basename "$t" .sh)" "$(header "$QA_ROOT/$t" level)" \
            "$(header "$QA_ROOT/$t" layer)" "$(header "$QA_ROOT/$t" title)"
    done
    exit 0
fi

STAMP="$(date -u +%Y%m%dT%H%M%SZ)"
QA_RUN="$REPO/output/qa/$STAMP-$QA_PROFILE-$LEVEL"
mkdir -p "$QA_RUN/logs"
chmod 700 "$QA_RUN"
export QA_ROOT REPO QA_RUN QA_TARGET QA_PROFILE PROFILE_FILE LEVEL
# shellcheck source=lib/qa.sh
source "$QA_ROOT/lib/qa.sh"

NEED_DEVICE=0
for t in "${SELECTED[@]}"; do
    case "$(header "$QA_ROOT/$t" layer)" in D|U) NEED_DEVICE=1 ;; esac
done

# --- Teardown: per-test restores, QA profile, master connection ----------
run_restores() {
    local f="$1"
    [ -s "$f" ] || { rm -f "$f"; return; }
    tac "$f" | while IFS= read -r cmd; do
        remote "$cmd" </dev/null >>"$QA_RUN/logs/restore.log" 2>&1 \
            || echo "RESTORE FAILED: $cmd" | tee -a "$QA_RUN/touched.txt"
    done
    rm -f "$f"
}

teardown() {
    local f
    for f in "$QA_RUN"/restore.*; do [ -e "$f" ] && run_restores "$f"; done
    if [ -f "$QA_RUN/fixtures" ]; then
        bash -c "source '$PROFILE_FILE'; source '$QA_ROOT/lib/qa.sh'; source '$QA_ROOT/lib/fixtures.sh'; qa_fixtures_teardown" \
            >>"$QA_RUN/logs/fixtures.log" 2>&1 || echo "TEST GAMES teardown FAILED (see logs/fixtures.log)" | tee -a "$QA_RUN/touched.txt"
    fi
    if [ -f "$QA_RUN/qa-profile" ]; then
        bash -c "source '$QA_ROOT/lib/qa.sh'; source '$QA_ROOT/lib/profile.sh'; source '$QA_ROOT/lib/fixtures.sh'; qa_profile_teardown" \
            >>"$QA_RUN/logs/qa-profile.log" 2>&1 || echo "QA profile teardown FAILED (see logs/qa-profile.log)" | tee -a "$QA_RUN/touched.txt"
    fi
    [ "$NEED_DEVICE" = 1 ] && remote 'rm -f /tmp/qa-sock /tmp/uinput-nav /tmp/drm-grab /tmp/evdev-press /tmp/latency-probe /tmp/netplay-host /tmp/qa-nav /tmp/qa-nav.log /tmp/qa-shot-*' </dev/null >/dev/null 2>&1
    rm -f "$QA_RUN/.credential"
    [ "$NEED_DEVICE" = 1 ] && remote -O exit >/dev/null 2>&1
}
trap teardown EXIT
trap 'echo; echo "interrupted"; exit 130' INT TERM

# --- Pre-flight -----------------------------------------------------------
# The console-side test tools live in /tmp: a test that restarts the console
# (WEB-3, needs reboot-ok) wipes them, so they are pushed again after every
# test when missing (2026-12-04: EMU-4/5 and the UI tests all failed after
# WEB-3 with "/tmp/qa-sock: not found").
push_tools() {
    local tool
    for tool in qa-sock uinput-nav drm-grab evdev-press latency-probe netplay-host; do
        [ -x "$REPO/.cache/nuubos/$tool" ] || continue
        remote "[ -x /tmp/$tool ] || { cat > /tmp/$tool && chmod 755 /tmp/$tool; }" < "$REPO/.cache/nuubos/$tool"
    done
}
QA_HAVE="${QA_PROFILE_HAVE:-}"
if [ "$NEED_DEVICE" = 1 ]; then
    if ! remote true; then echo "cannot reach $QA_TARGET" >&2; exit 2; fi
    if ! qa_idle; then echo "console busy (state is not idle): not starting" >&2; exit 2; fi
    INFO="$(remote_sh <<'EOF'
. /etc/os-release; echo "version=$VERSION_ID"
nuubos-updatectl status | grep -E '^(build|channel)='
nuubos-update-apply status | grep -E '^slot='
# The percentage the console shows (statusd, per-model curve): the gauge's
# own capacity reads ~20 points low on the CubeXX (29 % with 61 % shown,
# 2026-12-18); it is only the fallback.
b=none; for d in /sys/class/power_supply/*; do [ "$(cat $d/type 2>/dev/null)" = Battery ] && b=$(cat $d/capacity) && echo "charging=$(cat $d/status)" && echo "battery_gauge=$b" && break; done
s=$(nuubos-systemctl status 2>/dev/null | sed -n 's/^battery.percent=//p'); [ "$b" != none ] && [ -n "$s" ] && [ "$s" -ge 0 ] 2>/dev/null && b=$s; echo "battery=$b"
echo "model=$(tr -d '\0' < /proc/device-tree/model)"
echo "dmesg_lines=$(dmesg | wc -l)"
grep -q ' /media/sd2 ' /proc/mounts 2>/dev/null && echo have=sd2
iw dev wlan0 link 2>/dev/null | grep -q '^Connected' && echo have=wifi
EOF
)"
    echo "$INFO" > "$QA_RUN/device.txt"
    for h in $(echo "$INFO" | sed -n 's/^have=//p'); do QA_HAVE="$QA_HAVE $h"; done
    bat="$(echo "$INFO" | kv battery)"
    [ "$bat" = none ] || QA_HAVE="$QA_HAVE battery"
    # A run must not end in a low-battery shutdown: 30 % on battery, 10 % on the charger.
    if [ "$bat" != none ]; then
        min=30; [ "$(echo "$INFO" | kv charging)" = Charging ] && min=10
        if [ "$bat" -lt "$min" ]; then echo "battery $bat % (< $min %): not starting" >&2; exit 2; fi
    fi
    # Console-side test tools (tests/qa/device/build.sh), in /tmp for this run only.
    # A tool older than its source is rebuilt first (2026-12-18: UI-10 failed
    # with a uinput-nav from before its new "P" chord, which it ignored).
    for src in tests/qa/device/qa-sock.c tests/qa/device/evdev-press.c tests/qa/device/netplay-host.c tests/qa/device/gl-upload.c tests/qa/device/core-tilt.c tools/uinput-nav/uinput-nav.c tools/drm-grab/drm-grab.c tools/latency/latency-probe.c; do
        bin="$REPO/.cache/nuubos/$(basename "$src" .c)"
        if [ -x "$bin" ] && [ "$REPO/$src" -nt "$bin" ]; then
            echo "rebuilding the console test tools ($(basename "$bin") is older than its source)"
            "$REPO/tests/qa/device/build.sh" >/dev/null 2>&1 || { echo "tests/qa/device/build.sh failed" >&2; exit 2; }
            break
        fi
    done
    push_tools
    for tool in qa-sock uinput-nav drm-grab evdev-press latency-probe netplay-host; do
        [ -x "$REPO/.cache/nuubos/$tool" ] && QA_HAVE="$QA_HAVE $tool"
    done
    export QA_DMESG_START="$(echo "$INFO" | kv dmesg_lines)"
fi
export QA_HAVE

# --- Run ------------------------------------------------------------------
declare -A RESULT
PASS=0 FAIL=0 SKIP=0
T0=$(date +%s)
echo "nuubOS QA · level $LEVEL · $QA_PROFILE${QA_TARGET:+ · $QA_TARGET} · $STAMP"
[ -s "$QA_RUN/device.txt" ] && sed -n 's/^\(version\|build\|slot\|battery\|model\)=/  \1: /p' "$QA_RUN/device.txt"
for t in "${SELECTED[@]}"; do
    id="$(basename "$t" .sh)"
    title="$(header "$QA_ROOT/$t" title)"
    to="$(header "$QA_ROOT/$t" timeout)"; to="${to:-120}"
    needs="$(header "$QA_ROOT/$t" needs)"
    printf '%-8s %s\n' "$id" "$title"
    if [[ " $needs " == *" qa-profile "* ]] && [ ! -f "$QA_RUN/qa-profile" ]; then
        bash -c "source '$QA_ROOT/lib/qa.sh'; source '$QA_ROOT/lib/profile.sh'; qa_profile_setup" \
            >>"$QA_RUN/logs/qa-profile.log" 2>&1 || { echo "  FAIL QA profile setup (logs/qa-profile.log)"; RESULT[$id]=FAIL; FAIL=$((FAIL+1)); continue; }
    fi
    # A restart (WEB-3, BOOT-8) or a test that failed half way leaves the user's
    # own profile active: games launched then write their saves (2026-12-29).
    if [[ " $needs " == *" qa-profile "* ]]; then
        bash -c "source '$QA_ROOT/lib/qa.sh'; source '$QA_ROOT/lib/profile.sh'; qa_profile_ensure" \
            >>"$QA_RUN/logs/qa-profile.log" 2>&1 || { echo "  FAIL not in the QA profile, test not run (logs/qa-profile.log)"; RESULT[$id]=FAIL; FAIL=$((FAIL+1)); continue; }
    fi
    if [[ " $needs " == *" fixtures "* ]] && [ ! -f "$QA_RUN/fixtures" ]; then
        # Only the test games of the systems the selected tests name ("# games:",
        # none named: all of them): the console's card is written less.
        QA_GAMES=""
        for g in "${SELECTED[@]}"; do
            [[ " $(header "$QA_ROOT/$g" needs) " == *" fixtures "* ]] || continue
            gs="$(header "$QA_ROOT/$g" games)"
            [ -n "$gs" ] || { QA_GAMES=""; break; }
            QA_GAMES="$QA_GAMES $gs"
        done
        export QA_GAMES
        bash -c "source '$PROFILE_FILE'; source '$QA_ROOT/lib/qa.sh'; source '$QA_ROOT/lib/fixtures.sh'; qa_fixtures_setup" \
            >>"$QA_RUN/logs/fixtures.log" 2>&1 || { echo "  FAIL test games setup (logs/fixtures.log)"; RESULT[$id]=FAIL; FAIL=$((FAIL+1)); continue; }
    fi
    s=$(date +%s)
    QA_TEST="$id" timeout --foreground -k 10 "$to" bash -c "set -uo pipefail; source '$PROFILE_FILE'; source '$QA_ROOT/lib/qa.sh'; source '$QA_ROOT/lib/profile.sh'; source '$QA_ROOT/lib/fixtures.sh'; source '$QA_ROOT/lib/ui.sh'; source '$QA_ROOT/$t'" \
        > >(tee "$QA_RUN/logs/$id.log") 2>&1
    rc=$?
    wait
    run_restores "$QA_RUN/restore.$id"
    [ "$NEED_DEVICE" = 1 ] && remote true 2>/dev/null && push_tools
    d=$(( $(date +%s) - s ))
    case $rc in
        0) RESULT[$id]=PASS; PASS=$((PASS+1)) ;;
        77) RESULT[$id]=SKIP; SKIP=$((SKIP+1)) ;;
        124|137) RESULT[$id]=FAIL; FAIL=$((FAIL+1)); echo "  FAIL timeout after ${to}s" ;;
        *) RESULT[$id]=FAIL; FAIL=$((FAIL+1)) ;;
    esac
    printf '  -> %s (%ss)\n' "${RESULT[$id]}" "$d"
    echo "$d" > "$QA_RUN/logs/$id.secs"
done
TOTAL=$(( $(date +%s) - T0 ))

# --- Report ---------------------------------------------------------------
{
    echo "# nuubOS QA report"
    echo
    echo "- Level: **$LEVEL** · profile: $QA_PROFILE · target: ${QA_TARGET:-none} · $STAMP · ${TOTAL}s"
    [ -s "$QA_RUN/device.txt" ] && sed -n 's/^\(version\|build\|channel\|slot\|battery\|model\)=/- \1: /p' "$QA_RUN/device.txt"
    echo "- Result: **$PASS pass, $FAIL fail, $SKIP skip**"
    echo
    echo "| Test | Result | Time | Title |"
    echo "|---|---|---|---|"
    for t in "${SELECTED[@]}"; do
        id="$(basename "$t" .sh)"
        echo "| $id | ${RESULT[$id]:-not run} | $(cat "$QA_RUN/logs/$id.secs" 2>/dev/null || echo -)s | $(header "$QA_ROOT/$t" title) |"
    done
    echo
    echo "## Failures"
    for t in "${SELECTED[@]}"; do
        id="$(basename "$t" .sh)"
        [ "${RESULT[$id]:-}" = FAIL ] || continue
        echo; echo "### $id"; echo '```'; grep -E 'FAIL|#' "$QA_RUN/logs/$id.log" | head -40; echo '```'
    done
    echo
    echo "## Changed on the console (and restored)"
    if [ -s "$QA_RUN/touched.txt" ]; then sed 's/^/- /' "$QA_RUN/touched.txt"; else echo "- nothing"; fi
    if [ -f "$QA_ROOT/manual/$LEVEL.md" ]; then echo; cat "$QA_ROOT/manual/$LEVEL.md"; fi
} > "$QA_RUN/report.md"

echo
echo "== $PASS pass, $FAIL fail, $SKIP skip · ${TOTAL}s · report: $QA_RUN/report.md"
[ "$FAIL" = 0 ]
