#!/bin/sh
# Host test: a nearly full STATE loses the downloaded pictures only, a cut
# proxy.json always goes, everything of the user's stays.
export NUUBOS_MOUNTS=/dev/null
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
# USERDATA: the old caches go, the new one and everything else stays.
U="$T/data"; A="$U/users/a/appdata/retroarch"
for c in "$A/.cache" "$U/cache/emulators/pocketnative" "$U/roms/ports/.nuubos-home/.cache" "$U/roms/ports/.nuubos/home/.cache"; do
    mkdir -p "$c/mesa_shader_cache/ab" "$c/mesa_shader_cache_db/part0" "$c/mesa_shader_cache_db/part3" \
        "$c/mesa_shader_cache_db/part4" "$c/mesa_shader_cache_db/part10" "$c/mesa_shader_cache_db/part49" "$c/zakuro"
    : > "$c/mesa_shader_cache/ab/cd"; : > "$c/zakuro/p"
done
mkdir -p "$U/roms/ports/game/mesa_shader_cache"; : > "$A/retroarch.cfg"
printf '#!/bin/sh\necho "$@" >> "%s/scraper.log"\n' "$T" > "$T/scraper"; chmod +x "$T/scraper"
export NUUBOS_SCRAPER="$T/scraper"
sh "$here/../src/nuubos-state-tidy" "$T" "$U"
ck "USERDATA not mounted: nothing done" '[ -e "$A/.cache/mesa_shader_cache/ab/cd" ] && [ ! -e "$T/scraper.log" ]'
echo "/dev/x $U exfat rw 0 0" > "$T/mounts"
mkdir -p "$T/none/update"; echo b > "$T/none/update/trying"
NUUBOS_MOUNTS="$T/mounts" sh "$here/../src/nuubos-state-tidy" "$T/none" "$U"
ck "an update on trial: the sheets are not touched" '[ ! -e "$T/scraper.log" ]'
rm "$T/none/update/trying"
NUUBOS_MOUNTS="$T/mounts" sh "$here/../src/nuubos-state-tidy" "$T/none" "$U"
ck "the old caches go" '[ -z "$(find "$U/users" "$U/cache" "$U/roms/ports/.nuubos" "$U/roms/ports/.nuubos-home" -name mesa_shader_cache)" ]'
ck "parts past the fourth go" '[ -z "$(find "$U" -name part4 -o -name part10 -o -name part49)" ]'
ck "the new cache stays" '[ "$(find "$U" -name part0 -o -name part3 | wc -l)" = 8 ]'
ck "the rest stays" '[ "$(find "$U" -path "*zakuro/p" | wc -l)" = 4 ] && [ -e "$A/retroarch.cfg" ] && [ -d "$U/roms/ports/game/mesa_shader_cache" ]'
ck "the scraper tidies its own" '[ "$(cat "$T/scraper.log")" = tidy ]'
[ $fail = 0 ] && echo "[PASS] state-tidy"; exit $fail
