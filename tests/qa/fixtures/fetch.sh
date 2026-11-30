#!/usr/bin/env bash
# Downloads the QA test games of roms.tsv into .cache/nuubos/qa-roms/<system>/
# (never into the repo or the image). The download is checked against its
# pinned sha256 ("-" = pinned in roms.tsv at the first download), then
# prepared by the optional 7th column:
#   -               the download is the game file
#   member:NAME     extract NAME from the downloaded zip as the game file
#   unzip:SUBDIR    unpack the zip's SUBDIR (or "." for all) into the folder <file>
#   repack          zip the contents of the archive's single top folder as <file> (Lutro)
#   text:CONTENT    no download: <file> holds CONTENT, \\n = new line (.scummvm ids, .m3u)
# Self-built test ROMs (fixtures/src, our own code) come from build.sh.
set -uo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/../../.." && pwd)"
OUT="${NUUBOS_QA_ROMS:-$REPO/.cache/nuubos/qa-roms}"
DL="$OUT/.dl"
TSV="$HERE/roms.tsv"
mkdir -p "$DL"
fail=0
pin() {
    python3 - "$TSV" "$1" "$2" <<'PY'
import sys
p, url, h = sys.argv[1:]
lines = open(p).read().split('\n')
for i, l in enumerate(lines):
    f = l.split('\t')
    if len(f) >= 4 and f[2] == url and f[3] == '-':
        f[3] = h; lines[i] = '\t'.join(f)
open(p, 'w').write('\n'.join(lines))
PY
}
while IFS=$'\t' read -r sys file url sum src why prep; do
    case "$sys" in ''|'#'*) continue ;; esac
    prep="${prep:--}"
    dst="$OUT/$sys/$file"
    mkdir -p "$(dirname "$dst")"
    if [ "${prep%%:*}" = text ]; then
        printf '%b\n' "${prep#text:}" > "$dst"; echo "ok   $sys/$file (text)"; continue
    fi
    raw="$DL/$(printf '%s' "$url" | sha256sum | cut -c1-16)"
    if [ ! -s "$raw" ]; then
        curl -fsSL --retry 2 -o "$raw.part" "$url" && mv "$raw.part" "$raw" || { echo "FAIL download $sys/$file"; rm -f "$raw.part"; fail=1; continue; }
    fi
    got="$(sha256sum "$raw" | cut -c1-64)"
    if [ "$sum" = "-" ]; then
        pin "$url" "$got"; echo "pinned $sys/$file $got"
    elif [ "$got" != "$sum" ]; then
        echo "FAIL checksum $sys/$file (got $got)"; fail=1; continue
    fi
    [ -e "$dst" ] && { echo "ok   $sys/$file"; continue; }
    case "$prep" in
        -) cp "$raw" "$dst" ;;
        member:*) unzip -p "$raw" "${prep#member:}" > "$dst.part" && [ -s "$dst.part" ] && mv "$dst.part" "$dst" ;;
        unzip:*) t="$(mktemp -d)"; unzip -q "$raw" -d "$t" && cp -r "$t/${prep#unzip:}" "$dst" && chmod -R u=rwX,go=rX "$dst"; rm -rf "$t" ;;
        repack) python3 -I - "$raw" "$dst" <<'PY' ;;
import sys, zipfile
src, dst = sys.argv[1:]
with zipfile.ZipFile(src) as z, zipfile.ZipFile(dst + '.part', 'w', zipfile.ZIP_DEFLATED) as o:
    # Folder entries first: the Lutro core creates only the folders the zip
    # lists (as `zip -r` writes them), never a file's parent folders.
    for i in sorted(z.infolist(), key=lambda i: (not i.is_dir(), i.filename)):
        name = i.filename.split('/', 1)[1] if '/' in i.filename else ''
        if name:
            o.writestr(name, b'' if i.is_dir() else z.read(i))
import os; os.replace(dst + '.part', dst)
PY
        *) echo "FAIL $sys/$file: unknown preparation $prep"; fail=1; continue ;;
    esac
    if [ -e "$dst" ]; then echo "ok   $sys/$file ($prep)"; else echo "FAIL prepare $sys/$file ($prep)"; rm -f "$dst.part"; fail=1; fi
done <<< "$(cat "$TSV")"
exit $fail
