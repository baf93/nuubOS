# title: UI on the host: every ui-shot scene at 5 resolutions renders, identical to the approved reference
# level: nightly
# layer: H
# timeout: 1800
# covers-from: ui-shot
langs="en"; [ "$LEVEL" = stable ] && langs="$(cd "$REPO/tests/qa/expect/ui-shot" && ls *.sha256 | sed 's/\.sha256$//' | tr '\n' ' ')"
for L in $langs; do
    exp="$QA_ROOT/expect/ui-shot/$L.sha256"
    if ! "$REPO/tools/ui-shot/run.sh" "$L" > "$QA_RUN/logs/ui-shot-$L.log" 2>&1; then
        qa_bad "$L: ui-shot failed (logs/ui-shot-$L.log)"; continue
    fi
    (cd "$REPO/output/ui-shot/$L" && sha256sum *.png) > "$QA_RUN/ui-shot-$L.sha256"
    qa_log "$L: $(wc -l < "$QA_RUN/ui-shot-$L.sha256") snapshots"
    [ -s "$exp" ] || { qa_bad "$L: no approved reference (tests/qa/ui/approve.sh $L)"; continue; }
    changed="$(join -j 2 <(sort -k2 "$exp") <(sort -k2 "$QA_RUN/ui-shot-$L.sha256") | awk '$2!=$3 {print $1}')"
    gone="$(comm -23 <(awk '{print $2}' "$exp" | sort) <(awk '{print $2}' "$QA_RUN/ui-shot-$L.sha256" | sort))"
    new="$(comm -13 <(awk '{print $2}' "$exp" | sort) <(awk '{print $2}' "$QA_RUN/ui-shot-$L.sha256" | sort))"
    scenes() { sed -E 's/_[0-9]+x[0-9]+\.png$//' | sort -u | tr '\n' ' '; }
    check "$L: no scene changed${changed:+: $(scenes <<<"$changed")}" test -z "$changed"
    check "$L: no scene disappeared${gone:+: $(scenes <<<"$gone")}" test -z "$gone"
    [ -n "$new" ] && qa_log "$L: new scenes to approve: $(scenes <<<"$new")"
    [ -n "$changed$new" ] && qa_log "compare output/ui-shot/$L/<scene>_<WxH>.png with .cache/nuubos/ui-golden/$L/, then tests/qa/ui/approve.sh $L"
done
qa_done
