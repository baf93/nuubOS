#!/usr/bin/env bash
# Approves the current ui-shot snapshots of LANG (default en) as the UI-H
# reference: the sha256 list goes to tests/qa/expect/ui-shot/<lang>.sha256
# (in the repo), the images to .cache/nuubos/ui-golden/<lang>/ (local, for
# looking at what changed). Run after looking at the changed scenes.
set -u
cd "$(dirname "$0")/../../.."
for L in "${@:-en}"; do
    src="output/ui-shot/$L"
    [ -d "$src" ] || { echo "no $src: run tools/ui-shot/run.sh $L first"; exit 1; }
    mkdir -p ".cache/nuubos/ui-golden/$L"
    rm -f ".cache/nuubos/ui-golden/$L"/*.png
    cp "$src"/*.png ".cache/nuubos/ui-golden/$L/"
    (cd "$src" && sha256sum *.png) > "tests/qa/expect/ui-shot/$L.sha256"
    echo "approved $L: $(wc -l < "tests/qa/expect/ui-shot/$L.sha256") snapshots"
done
