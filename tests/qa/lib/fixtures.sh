#!/usr/bin/env bash
# Test games on the console (docs/dev/qa.md "Test games"): copied once per run
# under roms/<system>/qa-fixtures/, scanned, removed at the end with the
# official delete (file + catalog entry) and a catalog comparison.

qa_fixtures_dir() { printf '%s\n' "${NUUBOS_QA_ROMS:-$REPO/.cache/nuubos/qa-roms}"; }

qa_fixtures_setup() {
    local fx s
    fx="$(qa_fixtures_dir)"
    "$QA_ROOT/fixtures/fetch.sh" >/dev/null || { echo "fetch.sh failed"; return 1; }
    "$QA_ROOT/fixtures/src/build.sh" >/dev/null || { echo "fixtures/src/build.sh failed (self-built test ROMs)"; return 1; }
    remote 'grep -v "^#" /userdata/library/catalog.tsv' | sort > "$QA_RUN/catalog.before"
    (cd "$fx" && ls) | { [ -n "${QA_GAMES:-}" ] && grep -xF "$(tr -s ' ' '\n' <<<"$QA_GAMES" | sed '/^$/d')" || cat; } > "$QA_RUN/fixtures"
    while read -r s; do
        remote "mkdir -p '/userdata/roms/$s/qa-fixtures'" </dev/null
        (cd "$fx/$s" && tar cf - .) | remote "tar xf - -C '/userdata/roms/$s/qa-fixtures'"
    done < "$QA_RUN/fixtures"
    remote 'nuubos-libraryctl scan' >/dev/null
    for _ in $(seq 1 90); do [ "$(remote 'nuubos-libraryctl status' | kv scanning)" = 0 ] && break; sleep 1; done
    printf 'fixtures: test games copied to roms/<system>/qa-fixtures, deleted at the end (catalog compared)\n' >> "$QA_RUN/touched.txt"
    echo "test games on the console: $(remote 'grep -c "/qa-fixtures/" /userdata/library/catalog.tsv')"
}

# Catalog ids of the test games of SYSTEM (all when empty): id<TAB>system<TAB>path
qa_fixture_games() {
    remote 'grep "/qa-fixtures/" /userdata/library/catalog.tsv' | awk -F'\t' -v s="$1" '$NF==1 && (s=="" || $2==s) {print $1"\t"$2"\t"$3}'
}

qa_fixtures_teardown() {
    local id
    [ -f "$QA_RUN/fixtures" ] || return 0
    for _ in 1 2 3 4 5 6; do qa_idle && break; sleep 5; done
    for id in $(remote 'grep "/qa-fixtures/" /userdata/library/catalog.tsv | cut -f1'); do
        remote "nuubos-libraryctl delete $id confirm" >/dev/null 2>&1
    done
    remote 'rm -rf /userdata/roms/*/qa-fixtures; nuubos-libraryctl scan' >/dev/null 2>&1
    for _ in $(seq 1 90); do [ "$(remote 'nuubos-libraryctl status' | kv scanning)" = 0 ] && break; sleep 1; done
    remote 'grep -v "^#" /userdata/library/catalog.tsv' | sort > "$QA_RUN/catalog.after"
    rm -f "$QA_RUN/fixtures"
    if diff -q "$QA_RUN/catalog.before" "$QA_RUN/catalog.after" >/dev/null; then
        echo "test games removed, catalog identical"
    else
        echo "CATALOG DIFFERS after removing the test games (see catalog.before/after)"; return 1
    fi
}

# qa_bios_missing SYSTEM: 0 when the console lacks a required BIOS for it
# (biosctl status "missing"); the EMU tests then skip that system's games.
qa_bios_missing() {
    [ -n "${QA_BIOS_STATE:-}" ] || QA_BIOS_STATE="$(remote 'nuubos-biosctl status' | awk -F'\t' '/^system=/ {sub("system=","",$1); print $1" "$4}')"
    grep -qx "$1 missing" <<<"$QA_BIOS_STATE"
}
