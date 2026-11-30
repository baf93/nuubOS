# title: Coverage: every feature item has a test (no new uncovered item, debt only shrinks)
# level: nightly
# layer: H
# timeout: 60
inv="$QA_ROOT/coverage/inventory.py"
python3 -I "$inv" --covered > "$QA_RUN/coverage.tsv" || { qa_bad "inventory failed"; qa_done; }
awk -F'\t' '{split($1,a,":"); k=a[1]; t[k]++; T++; if($2!=""){c[k]++;C++}} END {for (k in t) printf "%s %d/%d (%d%%)\n", k, c[k], t[k], 100*c[k]/t[k]; printf "TOTAL %d/%d (%d%%)\n", C, T, 100*C/T}' "$QA_RUN/coverage.tsv" | sort | while IFS= read -r l; do qa_log "$l"; done
if [ -s "$QA_RUN/daemons-robust.txt" ]; then
    r=$(grep -c . "$QA_RUN/daemons-robust.txt"); t=$(grep -c '^daemon:' "$QA_RUN/coverage.tsv")
    qa_log "daemon commands robust (DAEMONS-1, not counted as functional): $r/$t ($((100*r/t))%)"
fi
debt="$QA_ROOT/coverage/debt.txt"
new="$(awk -F'\t' '$2=="" {print $1}' "$QA_RUN/coverage.tsv" | sort | comm -23 - <(sort "$debt"))"
paid="$(awk -F'\t' '$2!="" {print $1}' "$QA_RUN/coverage.tsv" | sort | comm -12 - <(sort "$debt"))"
gone="$(sort "$debt" | comm -23 - <(cut -f1 "$QA_RUN/coverage.tsv" | sort))"
check "no new item without a test$( [ -n "$new" ] && echo ": $(echo $new)")" test -z "$new"
check "debt.txt has no covered or removed items (regenerate it)$( [ -n "$paid$gone" ] && echo ": $(echo $paid $gone | head -c 300)")" test -z "$paid$gone"
qa_done
