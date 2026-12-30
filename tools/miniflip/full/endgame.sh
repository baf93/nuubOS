#!/bin/bash
# endgame.sh NAME : 10 power key sleeps on Home, then 10 with the lid and 10 with the key over a game
cd ~/nuubos-diag/miniflip/full; n=$1; echo "Home, key"; ./endure.sh $n 10 power
python3 -I sh.py $n 6 "nuubos-emuctl launch abbd5b2093b141ac new" >/dev/null; sleep 40
echo "game, lid"; ./endure.sh $n 10 lid; echo "game, key"; ./endure.sh $n 10 power
python3 -I sh.py $n 8 'nuubos-emuctl status | grep -E "^(state|paused)"; dmesg | grep -ciE "oops|BUG:|soft lockup|out of memory"' | grep -aE '^(state|paused|[0-9]+$)'
