# title: Daemon functional tests in the host sandbox (tests/qa/host/d_*.py), in parallel
# level: nightly
# layer: H
# timeout: 600
command -v bwrap >/dev/null || qa_skip "needs bubblewrap (bwrap) on the host"
one() { local t="$1" n; n="$(basename "$t" .py)"; if python3 "$t" > "$QA_RUN/logs/$n.log" 2>&1; then echo "ok $n"; else echo "FAIL $n"; fi; }
export -f one; export QA_RUN
ls "$QA_ROOT"/host/d_*.py | xargs -P "$(nproc)" -I{} bash -c 'one "$@"' _ {} | sort > "$QA_RUN/d-host.txt"
while read -r r n; do
    if [ "$r" = ok ]; then qa_ok "$n ($(grep -c '^ok' "$QA_RUN/logs/$n.log") checks)"
    else qa_bad "$n:"; grep '^FAIL' "$QA_RUN/logs/$n.log" | head -10 | while IFS= read -r l; do qa_log "$l"; done; fi
done < "$QA_RUN/d-host.txt"
qa_done
