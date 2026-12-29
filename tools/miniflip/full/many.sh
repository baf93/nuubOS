#!/bin/sh
# many.sh : a library of 5000 titles (empty shells of games) in ten systems; real names' lengths, folders, a few in Asian characters
cd /userdata/roms || exit 1
for s in nes:nes snes:sfc gb:gb gbc:gbc gba:gba megadrive:md mastersystem:sms gamegear:gg pcengine:pce atari2600:a26; do
  d=${s%%:*}; e=${s#*:}; mkdir -p $d/many; i=0
  while [ $i -lt 500 ]; do i=$((i + 1))
    case $((i % 25)) in 0) n="冒険の物語 $i (Japan)" ;; *) n="Test Adventure of the Long Name $i - The $d Chapter (Europe) (En,Fr,De,Es,It) (Rev $((i % 4)))" ;; esac
    echo "$d $i" > "$d/many/$n.$e"
  done
done; sync; echo done > /tmp/many.done
