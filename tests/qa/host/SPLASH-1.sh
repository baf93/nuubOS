# title: Boot and closing screens: every renderer draws the same picture, Restart and Power Off have their dots in every language and fit every screen
# level: nightly
# layer: H
# timeout: 120
cd "$REPO"
out="$(sh tools/splash-check/run.sh 2>&1)"; rc=$?
[ $rc = 0 ] || while IFS= read -r l; do qa_log "$l"; done <<<"$out"
check "tools/splash-check" test $rc = 0
qa_done
