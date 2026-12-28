#!/usr/bin/env bash
# Builds the self-built QA test ROMs (one folder per system, our own code)
# into .cache/nuubos/qa-roms/<system>/ in the nuubos-qa-fixtures container.
# Rebuilt only when a source is newer than its ROM.
set -uo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/../../../.." && pwd)"
OUT="${NUUBOS_QA_ROMS:-$REPO/.cache/nuubos/qa-roms}"
IMG=nuubos-qa-fixtures:2
# PSP, in PSPSDK's own container, only when missing or older than its source:
# the input probe (white while a button is held) and the beat probe (30
# pictures a second with sound) and the save probe (a save every second).
PSPIMG=pspdev/pspdev@sha256:197b0f4e483ad9d1a24cf43a1656d2bd19ab372666421d181c37d2b5fbb0b945
for p in PadProbe:psp-probe BeatProbe:psp-beat SaveProbe:psp-save; do
    PSP="$OUT/psp/${p%%:*}/EBOOT.PBP" PSPSRC="$REPO/tools/latency/${p#*:}"
    [ ! -e "$PSP" ] || [ "$PSPSRC/main.c" -nt "$PSP" ] || continue
    mkdir -p "$(dirname "$PSP")"
    docker run --rm -u "$(id -u):$(id -g)" -v "$PSPSRC:/src:ro" -v "$(dirname "$PSP"):/out" -w /tmp "$PSPIMG" \
        sh -c 'cp -r /src /tmp/p && cd /tmp/p && make -s >/dev/null && cp EBOOT.PBP /out/' || { echo "FAIL building the PSP ${p%%:*}"; exit 1; }
done
stale=0
# Every ROM of the Makefile's "all" target: missing, or older than any source.
for rom in $(sed -n '/^all:/,/^$/p' "$HERE/Makefile" | grep -o '$(OUT)/[^ \\]*' | sed "s|\$(OUT)|$OUT|"); do
    if [ ! -e "$rom" ] || [ -n "$(find "$HERE" -type f -newer "$rom" | head -n1)" ]; then stale=1; fi
done
[ "$stale" = 1 ] || { echo "ok   self-built ROMs up to date"; exit 0; }
command -v docker >/dev/null || { echo "FAIL self-built ROMs: docker not available"; exit 1; }
docker image inspect "$IMG" >/dev/null 2>&1 || docker build -q -t "$IMG" "$HERE" >/dev/null || { echo "FAIL building $IMG"; exit 1; }
mkdir -p "$OUT/.dl"
# PC Engine CD boot sectors: HuC's IPL header (pce-devel/huc, Boost licence,
# the header every HuC-built CD carries), pinned; pcecd/ puts our code in it.
IPL="$OUT/.dl/ipl-scd.dat"
IPL_URL=https://raw.githubusercontent.com/pce-devel/huc/0230c17291c1e68508843949581afdec3d825912/examples/asm/elmer/include/ipl-scd.dat
IPL_SHA=bd8778ff7b01a2f55289ae369fead3d9d47fd32137e13be59079e4e29d354f39
[ -s "$IPL" ] || curl -fsSL -o "$IPL" "$IPL_URL" || { echo "FAIL download $IPL_URL"; exit 1; }
[ "$(sha256sum "$IPL" | cut -c1-64)" = "$IPL_SHA" ] || { echo "FAIL checksum $IPL"; exit 1; }
docker run --rm -u "$(id -u):$(id -g)" -v "$HERE:/src:ro" -v "$OUT:/out" -w /tmp "$IMG" \
    sh -c 'cp -r /src /tmp/s && make -s -f /tmp/s/Makefile SRC=/tmp/s OUT=/out all'
