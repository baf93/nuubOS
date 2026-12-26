#!/bin/sh
# Host test: when Home says "Searching for games" (library.rs scan_told). The
# look for new files at every start showed it for a moment (2026-12-26).
# Run: sh package/nuubos/nuubui-home/tests/scan-told.sh
HERE="$(cd "$(dirname "$0")" && pwd)"
RUSTC="$(command -v rustc || ls "$HERE"/../../../../output/*/host/bin/rustc 2>/dev/null | head -1)"
[ -n "$RUSTC" ] || { echo "[FAIL] no rustc: neither installed nor in output/*/host"; exit 1; }
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
{
    sed -n '/^fn scan_told(/,/^}$/p' "$HERE/../src/src/library.rs"
    cat <<'EOR'
fn main() {
    let mut fails = 0;
    for (what, scanning, asked, empty, want) in [
        ("a start with games: nothing said", true, false, false, false),
        ("the first look, no game yet: said", true, false, true, true),
        ("asked for in Settings: said", true, true, false, true),
        ("no scan: nothing said", false, true, true, false),
    ] {
        let ok = scan_told(scanning, asked, empty) == want;
        println!("[{}] {what}", if ok { "PASS" } else { "FAIL" });
        fails += !ok as i32;
    }
    std::process::exit(fails);
}
EOR
} > "$T/t.rs"
"$RUSTC" -o "$T/t" "$T/t.rs" 2>&1 && "$T/t"
