#!/bin/sh
# Host test: nuubos-themectl validation, install/update/remove, selection.
# Run: sh package/nuubos/nuubos-themes/tests/themes.sh [COMPILER]
# (COMPILER: a host nuubos-theme-build, default the last build's, else the tools build in .cache)
HERE="$(cd "$(dirname "$0")" && pwd)"
# The compiler of the last build (output/h700/host) when there is one:
# the .cache tools build goes stale between builds.
OUT="$HERE/../../../../output/h700/host/bin/nuubos-theme-build"
[ -x "$OUT" ] || OUT="$HERE/../../../../.cache/nuubos/themec-target/release/nuubos-theme-build"
BUILD="${1:-$OUT}"
[ -x "$BUILD" ] || { echo "[SKIP] themes: no compiler at $BUILD"; exit 0; }
CTL="$HERE/../src/nuubos-themectl"
T="$(mktemp -d)"
trap 'rm -rf "${T:?}"' EXIT
# A PC without zip (the console has it): the one call nuubos-themectl makes.
if ! command -v zip >/dev/null; then
    mkdir -p "$T/bin"
    cat > "$T/bin/zip" <<'Z'
#!/usr/bin/env python3
import sys, zipfile
assert sys.argv[1:4] == ['-q', '-X', '-@'], sys.argv
with zipfile.ZipFile(sys.argv[4], 'w', zipfile.ZIP_DEFLATED) as z:
    for n in sys.stdin.read().splitlines():
        z.write(n)
Z
    chmod +x "$T/bin/zip"; PATH="$T/bin:$PATH"; export PATH
fi
FAIL=0
ck() { if eval "$2"; then :; else echo "[FAIL] $1"; FAIL=1; fi; }
R="$T/r"; U=11111111-1111-1111-1111-111111111111
mkdir -p "$R/usr/share/nuubos" "$R/state/users/$U" "$R/userdata"
cp -r "$HERE/../src/themes" "$R/usr/share/nuubos/themes"
# As the image build does: every built-in compiled.
for d in "$R/usr/share/nuubos/themes"/*; do
    "$BUILD" --themes "$R/usr/share/nuubos/themes" "$d" "$d/compiled" >/dev/null || echo "[FAIL] compile built-in ${d##*/}"
done
printf 'NUUBOS_USER_SETTINGS_VERSION=1\n' > "$R/state/users/$U/settings.conf"
c() { NUUBOS_ROOT="$R" NUUBOS_THEME_BUILD="$BUILD" sh "$CTL" "$@"; }

# Every built-in folder (the count grew with the example themes).
NB=$(ls -d "$HERE/../src/themes"/*/ | wc -l)
ck "built-ins valid and listed" '[ "$(c list | grep -c "^theme=")" = "$NB" ]'
ck "default selected when none" 'c selected $U | grep -qx "id=nuubos"'
mk() { mkdir -p "$T/$1"; printf "%s" "$2" > "$T/$1/theme.conf"; }
GOOD='FORMAT=1
ID=neon
NAME=Neon
AUTHOR=Someone
VERSION=1.0
MIN_NUUBUI=0.5
accent=#ff00ff
'
mk neon "$GOOD"
ck "validate good" '[ "$(c validate "$T/neon")" = OK ]'
mk bad1 "$(printf '%s' "$GOOD" | sed s/FORMAT=1/FORMAT=2/)"; ck "format rejected" 'c validate "$T/bad1" | grep -q "ERR format"'
mk bad2 "$(printf '%s\nexec=rm -rf /\n' "$GOOD")"; ck "unknown key rejected" 'c validate "$T/bad2" | grep -q "ERR token.*exec"'
mk bad3 "$(printf '%s' "$GOOD" | sed 's/#ff00ff/red/')"; ck "bad color rejected" 'c validate "$T/bad3" | grep -q "ERR token.*accent"'
mk bad4 "$(printf '%s' "$GOOD" | sed 's/MIN_NUUBUI=0.5/MIN_NUUBUI=9.0/')"; ck "incompatible rejected" 'c validate "$T/bad4" | grep -q "ERR incompatible"'
mk bad5 "$(printf '%s' "$GOOD" | sed 's/ID=neon/ID=..\/x/')"; ck "bad id rejected" 'c validate "$T/bad5" | grep -q "ERR id"'
ck "install folder" 'c install "$T/neon" | grep -qx "OK neon" && [ -f "$R/userdata/themes/neon/theme.conf" ]'
ck "installed listed" 'c list | grep -q "^theme=neon	Neon	Someone	1.0	0	$R/userdata/themes/neon	neon$"'
(cd "$T" && mkdir -p pkg/neon && printf '%s' "$GOOD" | sed 's/VERSION=1.0/VERSION=2.0/' > pkg/neon/theme.conf && tar -C pkg -cf neon2.tar neon)
ck "update from tar" 'c install "$T/neon2.tar" | grep -qx "OK neon" && grep -q "VERSION=2.0" "$R/userdata/themes/neon/theme.conf"'
ck "invalid update keeps old" '! c install "$T/bad3" >/dev/null; grep -q "VERSION=2.0" "$R/userdata/themes/neon/theme.conf"'
ck "builtin id refused" 'mkdir -p "$T/fake" && sed "s/ID=neon/ID=nuubos/" "$T/neon/theme.conf" > "$T/fake/theme.conf" && c install "$T/fake" | grep -q "ERR builtin"'
ck "select" '[ "$(c select $U neon)" = OK ] && c selected $U | grep -qx "id=neon"'
ck "select unknown refused" 'c select $U nope | grep -q ERR'
ck "remove builtin refused" 'c remove nuubos | grep -q "ERR builtin"'
ck "remove resets users" '[ "$(c remove neon)" = OK ] && c selected $U | grep -qx "id=nuubos" && grep -qx "THEME=nuubos" "$R/state/users/$U/settings.conf"'
ck "broken selection falls back" 'echo "THEME=ghost" >> "$R/state/users/$U/settings.conf" && c selected $U | grep -qx "id=nuubos"'
ck "tokens resolve the user's mood" 'c select $U sakura >/dev/null && c tokens $U | grep -qx "accent=#ff6fae" && c tokens $U | grep -qx "id=sakura"'
ck "tokens of the active user" 'mkdir -p "$R/run/nuubos/user" && echo $U > "$R/run/nuubos/user/active" && c tokens | grep -qx "id=sakura"'
ck "splash palette of the active user" 'c splash-palette >/dev/null && grep -qx "accent=#ff6fae" "$R/etc/nuubos/splash.palette" && [ "$(wc -l < "$R/etc/nuubos/splash.palette")" = 4 ]'
ck "splash palette rewritten only on change" 'c splash-palette >/dev/null && [ ! -e "$R/etc/nuubos/splash.palette.tmp" ]'

# Format 2 (theme.json, compiled at install).
J='{"format":2,"id":"glow","name":"Glow","author":"A","version":"VER","min_nuubos":"1.1","moods":{"day":{"name":"Day","colors":{"accent":"#ff2fa0"}},"night":{"name":"Night","colors":{"accent":"#22d3ee","background":"#000000"}}}}'
mkj() { mkdir -p "$T/$1"; printf '%s' "$J" | sed "s/VER/$2/" > "$T/$1/theme.json"; }
mkj glow2 2.0
python3 -c 'import sys, zipfile; z = zipfile.ZipFile(sys.argv[1], "w"); z.write(sys.argv[2] + "/theme.json", "glow/theme.json"); z.close()' "$T/glow-2.0.nuubtheme" "$T/glow2"
ck "install .nuubtheme" 'c install "$T/glow-2.0.nuubtheme" | grep -qx "OK glow" && [ -f "$R/userdata/themes/glow/compiled/tokens-night.conf" ]'
ck "format 2 listed with its moods" 'c list | grep -q "^theme=glow	Glow	A	2.0	0	.*	day,night$"'
ck "moods" '[ "$(c moods glow | grep -c "^mood=")" = 2 ] && c moods glow | grep -q "^mood=night	Night$"'
mkj glow1 1.5
ck "older version refused" 'c install "$T/glow1" | grep -qx "ERR older 2.0" && grep -q "version=2.0" "$R/userdata/themes/glow/compiled/manifest.conf"'
ck "older version with --force" 'c install --force "$T/glow1" | grep -qx "OK glow" && grep -q "version=1.5" "$R/userdata/themes/glow/compiled/manifest.conf"'
ck "same or newer version replaces" 'c install "$T/glow2" | grep -qx "OK glow"'
ck "select a mood" '[ "$(c select $U glow night)" = OK ] && c selected $U | grep -qx "mood=night" && c tokens $U | grep -qx "background=#000000"'
ck "unknown mood refused" 'c select $U glow dusk | grep -qx "ERR mood"'
ck "default mood when none" 'c select $U glow >/dev/null && c tokens $U | grep -qx "accent=#ff2fa0" && ! grep -q "^MOOD=" "$R/state/users/$U/settings.conf"'
ck "every token in the tokens" 'c tokens $U | grep -q "^shape.radius-m=12$" && c tokens $U | grep -qx "text=#f5f6f8"'
ck "selected names the tokens file" 'c selected $U | grep -qx "tokens=$R/userdata/themes/glow/compiled/tokens-day.conf"'
# A theme built on glow: glow cannot go while it is there.
mkdir -p "$T/glowx" && printf '{"format":2,"id":"glowx","name":"Glow X","author":"B","version":"1","min_nuubos":"1.1","extends":"glow"}' > "$T/glowx/theme.json"
ck "theme on a user theme" 'c install "$T/glowx" | grep -qx "OK glowx" && grep -qx "accent=#ff2fa0" "$R/userdata/themes/glowx/compiled/tokens.conf"'
ck "base theme removal refused" 'c remove glow | grep -qx "ERR base glowx"'
# Inbox: .nuubtheme files dropped into themes/inbox.
mkdir -p "$R/userdata/themes/inbox" && cp "$T/glow-2.0.nuubtheme" "$R/userdata/themes/inbox/" && printf 'junk' > "$R/userdata/themes/inbox/broken.nuubtheme"
ck "inbox lists files" 'c inbox | grep -q "^inbox=glow-2.0.nuubtheme	glow	Glow	2.0	OK$" && c inbox | grep -q "^inbox=broken.nuubtheme	.*ERR archive"'
ck "inbox not listed as a theme" '! c list | grep -q "^theme=inbox"'
# Archive safety.
python3 -c 'import sys, zipfile; z = zipfile.ZipFile(sys.argv[1], "w"); z.writestr("../evil/theme.json", "{}"); z.close()' "$T/evil.nuubtheme"
ck "zip with .. refused" 'c install "$T/evil.nuubtheme" | grep -qx "ERR archive" && [ ! -e "$R/userdata/evil" ]'
# A Mood installed by nuubOS 1.0 (no compiled folder) still shows up.
mkdir -p "$R/userdata/themes/oldie" && printf '%s' "$GOOD" | sed 's/ID=neon/ID=oldie/' > "$R/userdata/themes/oldie/theme.conf"
ck "old Mood compiled on first use" 'c list | grep -q "^theme=oldie	" && [ -f "$R/userdata/themes/oldie/compiled/tokens.conf" ]'
# Compiled before 2026-12-26: the layout held the first mood's colours.
G="$R/userdata/themes/glow/compiled/manifest.conf"
sed -i /^layout=/d "$G"
ck "several moods compiled again once" 'c list >/dev/null && grep -qx "layout=2" "$G" && I=$(stat -c %i "$G") && c list >/dev/null && [ "$(stat -c %i "$G")" = "$I" ]'
# Theme sounds and music for audiod.
mkdir -p "$T/snd/sfx" && python3 -c 'import struct, sys; d = b"\0\0" * 64; f = struct.pack("<HHIIHH", 1, 1, 16000, 32000, 2, 16); open(sys.argv[1], "wb").write(b"RIFF" + struct.pack("<I", 36 + len(d)) + b"WAVE" + b"fmt " + struct.pack("<I", 16) + f + b"data" + struct.pack("<I", len(d)) + d)' "$T/snd/sfx/nav.wav" && printf 'ID3' > "$T/snd/home.mp3"
printf '{"format":2,"id":"snd","name":"Snd","author":"A","version":"1","min_nuubos":"1.1","sounds":{"navigation":"sfx/nav.wav"},"music":{"home":"home.mp3"}}' > "$T/snd/theme.json"
ck "theme with sounds" 'c install "$T/snd" | grep -qx "OK snd" && c select $U snd >/dev/null'
ck "assets linked" '[ "$(c assets $U)" = OK ] && [ "$(readlink "$R/run/nuubos/theme/sounds/navigation.wav")" = "$R/userdata/themes/snd/sfx/nav.wav" ] && [ -L "$R/run/nuubos/theme/music/home.mp3" ]'
ck "assets cleared for a theme without" 'c select $U nuubos >/dev/null && [ "$(c assets $U)" = OK ] && [ -z "$(ls "$R/run/nuubos/theme/sounds")" ]'
# The Web administration's editor: theme.json on stdin, live for the user.
E='{"format":2,"id":"mine","name":"Mine","author":"A","version":"1","min_nuubos":"1.1","extends":"nuubos","moods":{"m":{"name":"M","colors":{"accent":"#ff8800"}}}}'
ck "editor saves, installs and selects" 'printf "%s" "$E" | c edit mine $U | tail -n 1 | grep -qx OK && c selected $U | grep -qx "id=mine" && [ -f "$R/userdata/themes-edit/mine/theme.json" ]'
ck "editor saves again (same version)" 'printf "%s" "$E" | sed "s/#ff8800/#ff9900/" | c edit mine $U | tail -n 1 | grep -qx OK && grep -q "accent=#ff9900" "$R/userdata/themes/mine/compiled/tokens.conf"'
ck "editor shows the compiler error, keeps the theme" 'printf "%s" "$E" | sed "s/#ff9900/#zz/;s/#ff8800/#zz/" | c edit mine $U | grep -q "^ERR" && grep -q "accent=#ff9900" "$R/userdata/themes/mine/compiled/tokens.conf"'
ck "editor refuses a built-in id" 'printf "%s" "$E" | c edit nuubos $U | grep -qx "ERR builtin"'
ck "source of a theme" 'c source mine | grep -q "\"id\":\"mine\"" && c source jingle | grep -q "\"id\": \"jingle\""'
# One file with everything the theme uses, and back.
PNG='import base64, sys; open(sys.argv[1], "wb").write(base64.b64decode("iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mNk+M9QDwADhgGAWjR9awAAAABJRU5ErkJggg=="))'
TH="$R/userdata/themes"; ED="$R/userdata/themes-edit/mine"; mkdir -p "$ED/img"
python3 -c "$PNG" "$ED/img/bg.png"; python3 -c "$PNG" "$ED/img/replaced.png"
P="$(printf '%s' "$E" | sed 's/"moods"/"components":{"background":{"variant":"image","image":"img\/bg.png"}},"moods"/')"
ck "editor with a picture" 'printf "%s" "$P" | c edit mine $U | tail -n 1 | grep -qx OK'
ck "export: one file with the pictures in use" 'X="$(c export mine | sed -n "s/^OK //p")" && [ "$X" = "$TH/exports/mine-1.nuubtheme" ] && unzip -Z1 "$X" | sort | tr "\n" " " | grep -qx "img/bg.png theme.json "'
ck "export of a built-in refused" 'c export nuubos | grep -qx "ERR builtin"'
ck "export of a theme on a user theme refused" 'c export glowx | grep -qx "ERR base glow"'
ck "our folders are no themes" 'c export exports | grep -qx "ERR id" && ! c list | grep -Eq "^theme=(exports|versions|inbox)	"'
cp "$TH/exports/mine-1.nuubtheme" "$TH/inbox/mine.nuubtheme"
ck "removing a theme takes its versions" 'c version-save mine "By hand" | grep -q "^OK " && [ "$(c remove mine)" = OK ] && [ ! -e "$TH/versions/mine" ]'
ck "import: the same theme, selected, the file gone" 'c import mine.nuubtheme $U | grep -qx "OK mine" && c selected $U | grep -qx "id=mine" && [ -f "$TH/mine/img/bg.png" ] && [ ! -e "$TH/inbox/mine.nuubtheme" ]'
ck "opened in the editor with its pictures" 'c open mine | grep -q "\"id\":\"mine\"" && [ -f "$ED/img/bg.png" ] && [ ! -e "$ED/compiled" ]'
# Found 2026-12-28: the colour themes (theme.conf) had no source, so Edit
# and Duplicate failed on 11 of the 18 built-in themes.
for d in "$R/usr/share/nuubos/themes"/*; do
    t="${d##*/}"; mkdir -p "$T/src/$t"; c source "$t" > "$T/src/$t/theme.json"
    ck "source of $t compiles to the same colours" '"$BUILD" --themes "$R/usr/share/nuubos/themes" "$T/src/$t" "$T/src/$t/compiled" >/dev/null 2>&1; [ -f "$d/theme.json" ] || cmp -s "$T/src/$t/compiled/tokens.conf" "$d/compiled/tokens.conf"'
done
ck "import outside the inbox refused" 'c import ../mine.nuubtheme $U | grep -qx "ERR source"'
printf "%s" "$P" | sed 's/"version":"1"/"version":"3"/' | c edit mine $U >/dev/null
cp "$TH/exports/mine-1.nuubtheme" "$TH/inbox/mine.nuubtheme"
ck "import of an older one asks first" 'c import mine.nuubtheme $U | grep -qx "ERR older 3" && [ -f "$TH/inbox/mine.nuubtheme" ]'
N0="$(c versions mine | grep -c "	auto	")"
ck "forced: replaced, the editor starts from it, the other kept" 'c import --force mine.nuubtheme $U | grep -qx "OK mine" && c source mine | grep -q "\"version\":\"1\"" && [ "$(c versions mine | grep -c "	auto	")" = $((N0 + 1)) ]'
python3 -c 'import sys, zipfile; z = zipfile.ZipFile(sys.argv[1], "w", zipfile.ZIP_DEFLATED); z.writestr("theme.json", "{}"); z.writestr("img/big.png", b"\0" * (97 * 1024 * 1024)); z.close()' "$TH/inbox/big.nuubtheme"
ck "a package that unpacks to too much refused" 'c import big.nuubtheme $U | grep -qx "ERR size"'
# Versions: one by itself before the first change, by hand with a name.
c remove mine >/dev/null
printf "%s" "$P" > "$T/first.json"; mkdir -p "$ED/img"; python3 -c "$PNG" "$ED/img/bg.png"
c edit mine $U < "$T/first.json" >/dev/null
sed 's/#ff8800/#00aa00/' "$T/first.json" | c edit mine $U >/dev/null
sed 's/#ff8800/#0000aa/' "$T/first.json" | c edit mine $U >/dev/null
ck "one version kept by itself for a run of changes" '[ "$(c versions mine | grep -c "^version=.*	auto	$")" = 1 ]'
ck "a version by hand has its name" 'c version-save mine "Blue one" | grep -q "^OK " && c versions mine | grep -q "	named	Blue one$"'
A="$(c versions mine | sed -n 's/^version=\([0-9]*\)	auto.*/\1/p')"
B="$(c versions mine | sed -n 's/^version=\([0-9]*\)	named.*/\1/p')"
mv "$ED/img/bg.png" "$T/away.png"
ck "restore: colours and pictures back on the console" 'c version-restore mine $A $U | tail -n 1 | grep -qx OK && grep -q "accent=#ff8800" "$TH/mine/compiled/tokens.conf" && [ -f "$TH/mine/img/bg.png" ]'
ck "and what was there is kept too" '[ "$(c versions mine | grep -c "	auto	")" = 2 ] && c version-restore mine $B $U | tail -n 1 | grep -qx OK && grep -q "accent=#0000aa" "$TH/mine/compiled/tokens.conf"'
for i in 1 2 3 4 5 6 7 8 9 10 11 12; do c version-save mine >/dev/null; done
ck "ten by themselves at most, the named one stays" '[ "$(c versions mine | grep -c "	auto	")" = 10 ] && c versions mine | grep -q "	named	Blue one$"'
ck "a version removed" '[ "$(c version-remove mine $B)" = OK ] && ! c versions mine | grep -q named && c version-restore mine $B | grep -qx "ERR missing"'
ck "no staging left" '! ls -a "$R/userdata/themes" | grep -q "^\.stage"'
[ "$FAIL" = 0 ] && echo "[PASS] themes"
exit "$FAIL"
