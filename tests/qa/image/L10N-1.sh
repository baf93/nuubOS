# title: Strings: every language has every id of the English catalog
# level: nightly
# layer: I
# timeout: 30
D="$REPO/package/nuubos/nuubos-localization/src/i18n"
ids() { sed -n 's/^\([0-9]\{3,\}\)=.*/\1/p' "$1" | sort -u; }
en="$(ids "$D/en.lang")"
qa_log "$(wc -l <<<"$en") ids in en"
for f in "$D"/*.lang; do
    l="$(basename "$f" .lang)"; [ "$l" = en ] && continue
    miss="$(comm -23 <(echo "$en") <(ids "$f") | wc -l)"
    empty="$(grep -cE '^[0-9]+=$' "$f")"
    check "$l: no missing ids (missing $miss), no empty strings ($empty)" test "$miss" = 0 -a "$empty" = 0
done
qa_done
