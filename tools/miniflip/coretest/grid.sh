#!/bin/bash
# grid.sh OUT SECS PAR FRAMES TAG... : grid.py in the container
cd ~/nuubos-diag/miniflip; exec docker run --rm --name ct-grid-$1 --cpus 6 -u $(id -u):$(id -g) -v "$PWD":/w -v /home/baf/Projects/nuubOS-miniflip/output/miniflip/target:/t:ro -v /home/baf/Projects/nuubOS/.cache/nuubos/qa-roms:/qa:ro -v ${GAMES:?folder with the games of grid.txt}:/g:ro miniflip-dev:1 python3 -I /w/coretest/grid.py "$@"
