#!/bin/sh
# Host test: a nearly full STATE loses the downloaded pictures only, a cut
# proxy.json always goes, everything of the user's stays.
here="$(cd "$(dirname "$0")" && pwd)"; T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
fail=0; ck() { eval "$2" || { echo "[FAIL] $1"; fail=1; }; }
P="$T/users/a/secrets/raofflineproxy"
mkdir -p "$P/image_cache/static" "$T/users/a/secrets/other"; : > "$P/image_cache/static/1.png"
echo '{}' > "$P/proxy.json"; echo x > "$P/proxy.json.tmp.12"; echo k > "$P/award_secret.key"; echo t > "$T/users/a/secrets/other/tok"
NUUBOS_STATE_LOW_KB=0 sh "$here/../src/nuubos-state-tidy" "$T"
ck "room left: the pictures stay" '[ -e "$P/image_cache/static/1.png" ]'
ck "the cut file goes" '[ ! -e "$P/proxy.json.tmp.12" ]'
NUUBOS_STATE_LOW_KB=999999999999 sh "$here/../src/nuubos-state-tidy" "$T"
ck "nearly full: the pictures go" '[ ! -e "$P/image_cache" ]'
ck "the user's own stays" '[ -e "$P/proxy.json" ] && [ -e "$P/award_secret.key" ] && [ -e "$T/users/a/secrets/other/tok" ]'
[ $fail = 0 ] && echo "[PASS] state-tidy"; exit $fail
