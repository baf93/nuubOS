#!/usr/bin/env bash
# Real libretro cores for this PC, for pc-mem.py: pc-cores.sh MAIN_TREE [CORE ...]. Into output/minimal/cores/.
set -u
MAIN="$(cd "$1" && pwd)"; shift; ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; D="$ROOT/output/minimal/cores"; mkdir -p "$D"
one() {
	local n="$1" sub=. mk=Makefile
	case "$n" in gambatte|genesis-plus-gx) mk=Makefile.libretro ;; fceumm) mk=Makefile.libretro ;; snes9x) sub=libretro ;; pcsx-rearmed) mk=Makefile.libretro ;; esac
	[ -d "$D/$n" ] || { mkdir "$D/$n"; tar xf "$(ls -t "$MAIN"/dl/libretro-"$n"/*.tar.* | head -1)" -C "$D/$n" --strip-components=1; }
	if [ "$n" = mgba ]; then # the package's options
		local c="$MAIN/output/h700/host/bin/cmake" off=() o; for o in BUILD_{QT,SDL,GL,GLES2,GLES3,SHARED,STATIC} USE_{EPOXY,DISCORD_RPC,FFMPEG,EDITLINE} ENABLE_SCRIPTING; do off+=("-D$o=OFF"); done
		{ "$c" -S "$D/$n" -B "$D/$n/b" -DCMAKE_{C_COMPILER=gcc,CXX_COMPILER=g++,BUILD_TYPE=Release} -DBUILD_LIBRETRO=ON -DSKIP_LIBRARY=ON -DDISABLE_DEPS=ON "${off[@]}" && nice -n 19 make -j3 -C "$D/$n/b" mgba_libretro; } > "$D/$n.log" 2>&1
	else nice -n 19 make -s -j3 -C "$D/$n/$sub" -f "$mk" platform=unix GIT_VERSION=pc > "$D/$n.log" 2>&1; fi
	find "$D/$n" -name '*_libretro.so' -exec cp {} "$D/$n.so" \; ; ls -la "$D/$n.so" 2>/dev/null | cut -c20- || tail -3 "$D/$n.log"
}
for n in "${@:-fceumm}"; do one "$n" & done; wait
