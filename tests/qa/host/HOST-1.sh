# title: Package host tests (package/nuubos/*/tests), in parallel
# level: nightly
# layer: H
# timeout: 900
cd "$REPO"
one() {  # one TEST: runs it, prints "ok|FAIL|SKIP <test> <secs>"
    local t="$1" log s cmd
    log="$QA_RUN/logs/host-$(basename "$(dirname "$(dirname "$t")")")-$(basename "$t").log"
    case "$t" in *.py) cmd=(python3 "$t") ;; *) cmd=(sh "$t") ;; esac
    if [ "$(basename "$t")" = cast.py ] && [ -z "${NUUBOS_CAST_SESSION:-}" ] && ! command -v nuubos-cast-session >/dev/null; then
        echo "SKIP $t needs NUUBOS_CAST_SESSION (host build of nuubos-cast-session)"; return
    fi
    s=$(date +%s)
    if "${cmd[@]}" > "$log" 2>&1; then echo "ok $t $(( $(date +%s) - s ))s"; else echo "FAIL $t log:${log#$QA_RUN/}"; fi
}
export -f one
export REPO QA_RUN
ls package/nuubos/*/tests/*.py package/nuubos/*/tests/*.sh package/emulators/common/tests/*.sh | grep -v '/range_server.py$' \
    | xargs -P "$(nproc)" -I{} bash -c 'one "$@"' _ {} > "$QA_RUN/host-1.txt"
while read -r r t rest; do
    case "$r" in ok) qa_ok "$t ($rest)" ;; SKIP) qa_log "SKIP $t: $rest" ;; *) qa_bad "$t ($rest)" ;; esac
done < <(sort -k2 "$QA_RUN/host-1.txt")
qa_done
