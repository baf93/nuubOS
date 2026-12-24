#!/bin/sh
# Host test of the theme catalogue: make-catalog.py signs with a test
# release key, nuubos-themestore (built for the host against a local HTTP
# server and a fake themectl) lists and installs, and refuses a changed
# catalogue or package.
#   sh package/nuubos/nuubos-themes/tests/store.sh COMPILER
set -u
ROOT=$(cd "$(dirname "$0")/../../../.." && pwd)
T=$(mktemp -d)
PORT=$((20000 + $$ % 20000))
fail() { echo "[FAIL] $*"; kill "$SRV" 2>/dev/null; rm -rf "$T"; exit 1; }
# COMPILER: default the last build's (HOST-1 runs it without arguments).
B="${1:-$ROOT/output/h700/host/bin/nuubos-theme-build}"
[ -x "$B" ] || { echo "[SKIP] store: no compiler at $B"; rm -rf "$T"; exit 0; }
export NUUBOS_THEME_BUILD="$B" NUUBOS_RELEASE_PUBKEY="$T/key.pub"
PHRASE=$(python3 "$ROOT/tools/ota/release-key.py" new | sed -n 's/^    //p' | head -n 1)
[ -n "$PHRASE" ] || fail "test key"
export NUUBOS_RELEASE_PASSPHRASE="$PHRASE"
python3 "$ROOT/tools/themes/make-catalog.py" "$T/www" "$ROOT/package/nuubos/nuubos-themes/src/themes/jingle" > "$T/make.log" 2>&1 || { cat "$T/make.log"; fail "make-catalog"; }
grep -q '^theme=jingle	' "$T/www/catalog" || fail "jingle not in the catalogue"
cat > "$T/themectl" <<EOS
#!/bin/sh
cp "\$3" "$T/installed.nuubtheme"
EOS
chmod +x "$T/themectl"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -Wno-format-truncation \
    -DSTORE_PUBKEY_HEX="\"$(tr -d ' \n' < "$T/key.pub")\"" -DSTORE_TEST_URL="\"http://127.0.0.1:$PORT/\"" \
    -DSTORE_DIR="\"$T/store\"" -DTHEMECTL="\"$T/themectl\"" \
    "$ROOT/package/nuubos/nuubos-themes/src/themestore.c" -o "$T/themestore" -lcurl -lsodium || fail "build"
(cd "$T/www" && exec python3 -m http.server "$PORT" --bind 127.0.0.1) > /dev/null 2>&1 &
SRV=$!
sleep 1
"$T/themestore" list > "$T/list" || { cat "$T/list"; fail "list"; }
grep -q '^theme=jingle	' "$T/list" && grep -q '^ok=1' "$T/list" || fail "list output"
"$T/themestore" get jingle > "$T/get" && grep -q '^ok=1' "$T/get" || { cat "$T/get"; fail "get"; }
unzip -l "$T/installed.nuubtheme" | grep -q 'theme.json' || fail "package content"
"$T/themestore" get nothing | grep -q '^error=unknown' || fail "unknown id accepted"
# A changed package is refused (SHA-256), a changed catalogue too (signature).
f=$(ls "$T/www"/jingle-*.nuubtheme)
printf 'x' >> "$f"
"$T/themestore" get jingle | grep -q '^error=download' || fail "changed package accepted"
sed -i 's/Jingle/Jungle/' "$T/www/catalog"
rm -rf "$T/store"
"$T/themestore" list | grep -q '^error=catalog' || fail "changed catalogue accepted"
kill "$SRV"
rm -rf "$T"
echo "[PASS] theme store"
