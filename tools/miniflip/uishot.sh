#!/bin/bash
# uishot.sh [lang] : the interface at 752x560 from the miniflip worktree, own build folder (env ONLY, SIZES, SCENES as in tools/ui-shot/run.sh)
M=~/Projects/nuubOS; W=~/Projects/nuubOS-miniflip; O=~/nuubos-diag/miniflip/build/ui; L=${1:-en}
mkdir -p $O/target $O/fclink $O/$L; ln -sf /usr/lib/x86_64-linux-gnu/libfontconfig.so.1 $O/fclink/libfontconfig.so
docker run --rm --name uishot-mf --cpus 8 -u $(id -u):$(id -g) -e HOME=/tmp -e LANG_FILE=/i18n/$L.lang -e ONLY -e SCENES -e THEME_PREVIEWS -e THEME_TOUR -e SIZES="${SIZES:-752x560}" \
 -e CARGO_HOME=/workspace/dl/br-cargo-home -e CARGO_TARGET_DIR=/target -e RUSTFLAGS="-L native=/fclink -L native=/usr/lib/x86_64-linux-gnu -L native=/lib/x86_64-linux-gnu" \
 -e PATH=/usr/bin:/bin:/workspace/output/h700/host/bin -v $M:/workspace:ro -v $M/dl:/workspace/dl -v $O/fclink:/fclink:ro -v $W/tools/ui-shot:/shot:ro -v $O/target:/target \
 -v $W/package/nuubos/nuubui-home/src/ui:/ui:ro -v $W/package/nuubos/nuubos-quick-menu/src/ui:/qm:ro -v $W/package/nuubos/nuubos-localization/src/i18n:/i18n:ro \
 -v $O/$L:/out -v /usr/share/fonts:/usr/share/fonts:ro -w /shot nuubos-dev:0.5 sh -c \
 'cargo build --offline --profile fast --locked --target-dir /target > /tmp/b 2>&1; rc=$?; grep -E "^error" -A8 /tmp/b; tail -1 /tmp/b; [ $rc = 0 ] || exit 1; /target/fast/ui-shot; [ -n "$ONLY$SCENES$THEME_PREVIEWS" ] || SCENES=qm /target/fast/ui-shot'
ls $O/$L/*.png | wc -l
