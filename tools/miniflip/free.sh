#!/bin/bash
# free.sh : exit 0 when the PC is free for the Mini Flip work (no Beacon build or test); else says what runs
r=$(ps -eo pid,etime,args | grep -E 'compile\.sh|tests/qa|make .*output/h700|nuubos-dev:' | grep -vE 'grep|free\.sh' | cut -c1-120)
d=$(docker ps --format '{{.Names}} {{.Image}}' | grep -v miniflip-dev)
[ -z "$r$d" ] && { echo free; exit 0; }; echo "busy:"; echo "$r"; echo "$d"; exit 1
