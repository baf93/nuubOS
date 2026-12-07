#!/bin/sh
# Bulk deploy, step 2, on the console in /tmp/bd (new.md5, new.lnk copied
# there): the files and links that differ, into devdiff.txt; prints the count.
cd /tmp/bd || exit 1
md5sum -c new.md5 2>/dev/null | grep -v ': OK$' | sed 's/: FAILED.*//; s/^\///' > devdiff.txt
while IFS="$(printf '\t')" read n l; do [ "$(readlink "/$n" 2>/dev/null)" = "$l" ] || echo "$n"; done < new.lnk >> devdiff.txt
wc -l < devdiff.txt
