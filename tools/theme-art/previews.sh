#!/usr/bin/env bash
# The theme gallery's pictures of the built-in themes: Home (Recently
# Played, ui-shot's homebrew library) wearing each compiled theme, one per
# screen shape, in <theme>/previews/<class>.jpg (themes.rs card_source);
# the other colour variants of a theme in <class>-<mood>.jpg.
# Needs the themes compiled into output/h700/target (nuubos-themes build).
# Run again after a change to a built-in theme or to Home's look.
set -u
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
SRC="$ROOT/package/nuubos/nuubos-themes/src/themes"
# THEMES_BUILT: another folder of compiled themes (inside the repository).
BUILT="${THEMES_BUILT:-output/h700/target/usr/share/nuubos/themes}"
ids=$(ls "$SRC")
dirs=""
for id in $ids; do
    [ -f "$ROOT/$BUILT/$id/compiled/tokens.conf" ] || { echo "not compiled: $id (build nuubos-themes)"; exit 1; }
    dirs="$dirs /workspace/$BUILT/$id"
    for mood in $(sed -n 's/^moods=[^,]*,\{0,1\}//p' "$ROOT/$BUILT/$id/compiled/manifest.conf" | tr , ' '); do
        dirs="$dirs /workspace/$BUILT/$id#$mood"
    done
done
THEME_PREVIEWS="$dirs" "$ROOT/tools/ui-shot/run.sh" en || exit 1
for dir in $dirs; do
    id="${dir##*/}"; mood=""
    case "$id" in *#*) mood="-${id#*#}"; id="${id%%#*}" ;; esac
    mkdir -p "$SRC/$id/previews"
    for m in 640x480:4x3 720x720:1x1 720x480:3x2 1280x720:16x9; do
        png="$ROOT/output/ui-shot/en/preview_${id}${mood}_${m%%:*}.png"
        [ -f "$png" ] || { echo "missing $png"; exit 1; }
        # HDMI shows bigger cards (720 logical lines): a wider 16:9 picture.
        size='560x420>'; [ "${m##*:}" = 16x9 ] && size='720x405>'
        magick "$png" -resize "$size" -strip -quality 84 "$SRC/$id/previews/${m##*:}${mood}.jpg"
    done
done
du -sh "$SRC"/*/previews | sort -h | tail -3
