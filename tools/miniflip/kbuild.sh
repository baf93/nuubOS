#!/bin/bash
# kbuild.sh : builds 7.4 in the container (55 s at a time), prints the errors
cd ~/nuubos-diag/miniflip; timeout 55 docker run --rm --name k74 --cpus 7 -u $(id -u):$(id -g) -e HOME=/tmp -v "$PWD":/w miniflip-dev:1 nice -n 10 /w/k74.sh "$@"; docker kill k74 >/dev/null 2>&1
grep -E "error:|No rule|undefined ref|ERROR|not found" build/k74.log | sed 's#/w/src/linux-74/##' | cut -c1-230 | sort -u | head -40; tail -2 build/k74.log | cut -c1-200
