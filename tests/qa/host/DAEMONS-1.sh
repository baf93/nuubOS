# title: Every C daemon, unmodified, in the host sandbox survives every command (bare and junk arguments)
# level: nightly
# layer: H
# timeout: 600
command -v bwrap >/dev/null || qa_skip "needs bubblewrap (bwrap) on the host"
[ -d "$REPO/output/h700/target/usr/share/nuubos" ] || qa_skip "needs output/h700/target (the image's /usr/share/nuubos)"
python3 "$QA_ROOT/host/daemons.py" > "$QA_RUN/daemons.txt" 2>&1
rc=$?
grep '^robust ' "$QA_RUN/daemons.txt" | cut -d' ' -f2 > "$QA_RUN/daemons-robust.txt"
while IFS= read -r l; do
    case "$l" in ok*) qa_ok "${l#ok   }" ;; SKIP*) qa_log "${l}" ;; FAIL*) qa_bad "${l#FAIL }" ;; esac
done < <(grep -E '^(ok|SKIP|FAIL)' "$QA_RUN/daemons.txt")
[ $rc = 0 ] || QA_FAILED=1
qa_done
