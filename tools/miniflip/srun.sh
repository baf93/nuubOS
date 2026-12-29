#!/bin/bash
# srun.sh NAME DIR SECONDS UNTIL : official system in the background, headless (log DIR/serial.log)
MF=${MF-1}; cd ~/nuubos-diag/miniflip; rm -f $2/serial.log; docker run -d --rm --name $1 --cpus 4 -e D=$2 -e U=$U -e NOR=$NOR ${MF:+-e MINIFLIP=1} -u $(id -u):$(id -g) -e HOME=/tmp -v "$PWD":/w miniflip-dev:1 bash -c "cd /w; ./stockrun.sh $3 '$4'"
