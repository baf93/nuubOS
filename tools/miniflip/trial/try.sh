#!/bin/bash
# try.sh : builds the module, makes the card, starts the trial in the background
cd ~/nuubos-diag/miniflip; docker run --rm --cpus 5 -u $(id -u):$(id -g) -e HOME=/tmp -v "$PWD":/w miniflip-dev:1 bash -c '/w/trial/vk.sh M=/w/trial/mod modules 2>&1 | grep -i "error\|warning: [^/S]"; arm-linux-gnueabihf-strip -g /w/trial/mod/nbjump.ko -o /w/trial/card/nuubos/nbjump.ko'
trial/mk.sh; docker kill nbtrial >/dev/null 2>&1; sleep .5; ./srun.sh nbtrial trial/run ${1:-170} 'T END|Kernel panic' >/dev/null
