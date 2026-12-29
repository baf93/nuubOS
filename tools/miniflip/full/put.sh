#!/bin/bash
# put.sh NAME FILE TO: a small file into the guest through its serial shell
cd ~/nuubos-diag/miniflip/full; python3 -I sh.py $1 3 "rm -f /tmp/p64" >/dev/null
base64 -w 500 "$2" | while read -r l; do python3 -I sh.py $1 4 "echo $l >> /tmp/p64" >/dev/null; done
python3 -I sh.py $1 4 "base64 -d /tmp/p64 > $3; sha256sum $3" | grep -q "$(sha256sum < "$2" | cut -c1-64)" && echo "put ok" || echo "put FAILED"
