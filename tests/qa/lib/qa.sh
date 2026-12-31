#!/usr/bin/env bash
# Helpers for tests/qa (docs/dev/qa.md). Sourced by run.sh and by every test
# (each test runs in its own bash process with this file sourced).
#
# Exit codes of a test: 0 pass, 1 fail, 77 skip (the reason is the last
# qa_skip line). A test never prints secrets: use qa_secret for the
# device credential.

QA_SKIP=77

# --- SSH ------------------------------------------------------------------
# NUUBOS_QA_SSH: ssh command (default "ssh"; for password-only consoles
# point it at a wrapper that supplies the password, e.g. the askpass
# wrappers of the maintainer). One master connection per run.
qa_ssh_opts() {
    printf '%s\n' -o ConnectTimeout=7 -o ServerAliveInterval=5 -o ServerAliveCountMax=3 \
        -o ControlMaster=auto -o "ControlPath=${XDG_RUNTIME_DIR:-/tmp}/nuubos-qa-%C" -o ControlPersist=120
}

remote() {
    local opts
    mapfile -t opts < <(qa_ssh_opts)
    ${NUUBOS_QA_SSH:-ssh} "${opts[@]}" "$QA_TARGET" "$@"
}

# remote_sh <<'EOF' ... EOF: a script on stdin, run by the console's sh.
remote_sh() {
    local opts
    mapfile -t opts < <(qa_ssh_opts)
    ${NUUBOS_QA_SSH:-ssh} "${opts[@]}" "$QA_TARGET" 'sh -s'
}

# Host-side address of the console (for curl from the host).
qa_host() { printf '%s\n' "${QA_TARGET#*@}"; }

# --- Results --------------------------------------------------------------
qa_log()  { printf '  # %s\n' "$*"; }
qa_ok()   { printf '  ok   %s\n' "$*"; }
qa_bad()  { printf '  FAIL %s\n' "$*"; QA_FAILED=1; }
# What has already failed stays a failure.
qa_skip() { printf '  SKIP %s\n' "$*"; [ "${QA_FAILED:-0}" = 0 ] || exit 1; exit "$QA_SKIP"; }
QA_FAILED=0
qa_done() { exit "$QA_FAILED"; }

# check "description" command...: ok/FAIL line, test continues.
check() {
    local what="$1"; shift
    # The result too: "check ... || qa_done" stops the test (it never did
    # until 2026-12-29).
    if "$@"; then qa_ok "$what"; else qa_bad "$what"; return 1; fi
}

# Record something user-visible that the test changed and restored.
qa_touched() { printf '%s: %s\n' "$QA_TEST" "$*" >> "$QA_RUN/touched.txt"; }

# Commands run on the console after this test, in reverse order, even
# when the test fails or times out (run.sh executes them).
qa_restore() { printf '%s\n' "$*" >> "$QA_RUN/restore.$QA_TEST"; }

# --- Guards ---------------------------------------------------------------
qa_idle() { remote 'nuubos-emuctl status' 2>/dev/null | grep -qx 'state=idle'; }

qa_require_idle() {
    qa_idle || { qa_bad "console busy (a game is running): stopping"; exit 1; }
}

qa_needs() {
    # The runner exports QA_HAVE="wifi sd2 ..." from the profile + probes.
    local n
    for n in "$@"; do
        case " $QA_HAVE " in *" $n "*) ;; *) qa_skip "needs $n" ;; esac
    done
}

# key=value from a status-style output on stdin.
kv() { sed -n "s/^$1=//p" | head -n1; }

# Store the device credential in a file only the runner can read and
# echo nothing. Usage: pw=$(qa_secret)
qa_secret() {
    if [ ! -s "$QA_RUN/.credential" ]; then
        ( umask 077; remote 'nuubos-remotectl credential show' | head -n1 | tr -d '\r\n' > "$QA_RUN/.credential" )
    fi
    cat "$QA_RUN/.credential"
}

# Functions usable inside `check "..." bash -c '...'`.
export -f qa_ssh_opts remote remote_sh qa_host kv

# --- Web administration (from the host) -----------------------------------
# web_curl PATH [curl args]: HTTPS to the console, self-signed cert, cookie jar
# per test.
web_curl() {
    local path="$1"; shift
    curl -sk --max-time 15 -b "$QA_RUN/web.$QA_TEST.cookies" -c "$QA_RUN/web.$QA_TEST.cookies" \
        "$@" "https://$(qa_host)$path"
}

# web_login: signs in with the device credential; 0 on success.
web_login() {
    local pw code
    pw="$(qa_secret)"
    [ -n "$pw" ] || return 1
    code="$(printf '{"user":"root","password":"%s"}' "$pw" | web_curl /api/login -o /dev/null -w '%{http_code}' \
        -H 'Content-Type: application/json' -H 'X-NuubOS: 1' -H "Origin: https://$(qa_host)" --data-binary @-)"
    [ "$code" = 200 ]
}

# web_on: makes sure Web Administration runs, restores the user's setting
# after the test.
web_on() {
    local st
    st="$(remote 'nuubos-remotectl status')"
    if [ "$(kv web <<<"$st")" != 1 ]; then
        remote 'nuubos-remotectl set web 1' >/dev/null || return 1
        qa_restore 'nuubos-remotectl set web 0'
        qa_touched "Web Administration turned on for the test, off again after"
    fi
    for _ in $(seq 1 20); do
        [ "$(remote 'nuubos-remotectl status' | kv running_web)" = 1 ] && return 0
        sleep 1
    done
    return 1
}

# qsock SOCKET LINE [SECONDS]: one raw line to a service socket on the console
# (tests/qa/device/qa-sock, pushed to /tmp by the runner); "\t" = tab.
qsock() {
    remote "/tmp/qa-sock '$1' '$2' ${3:-5}" </dev/null
}
export -f qsock
