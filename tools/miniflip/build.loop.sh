#!/bin/bash
# build.loop.sh : kernel and device trees, as many 55 s rounds as needed
cd ~/nuubos-diag/miniflip; for i in 1 2 3 4 5 6 7 8; do ./kbuild.sh zImage dtbs > build/round-build.log 2>&1; grep -q '^make 0' build/round-build.log && { echo built $i; exit 0; }; done; cat build/round-build.log; exit 1
