#!/bin/sh
# On the console, for EMU-12: starts one game of each "system core game" line
# of standard input with RetroArch's log at debug level and keeps what the
# core says each button of player 1 does, in /tmp/qa-pads/<system>.<core>.
# The caller has the QA profile active, sets the log level and puts it back.
rm -rf /tmp/qa-pads; mkdir -p /tmp/qa-pads
state() { nuubos-emuctl status </dev/null | sed -n 's/^state=//p'; }
while read -r sys core game; do
    [ "$(state)" = idle ] || { echo "$sys $core busy"; exit 1; }
    nuubos-emuctl game-set "$game" "$sys" core "$core" </dev/null >/dev/null
    : > /run/nuubos/diagnostics/retroarch.log
    nuubos-emuctl launch "$game" new </dev/null >/dev/null
    i=0
    while [ $i -lt 25 ]; do
        sleep 1; i=$((i + 1))
        [ $i -gt 4 ] && [ "$(state)" = running ] && break
    done
    cp /run/nuubos/diagnostics/retroarch.log "/tmp/qa-pads/$sys.$core"
    nuubos-emuctl quit </dev/null >/dev/null
    i=0
    while [ $i -lt 25 ] && [ "$(state)" != idle ]; do sleep 1; i=$((i + 1)); done
    nuubos-emuctl game-reset "$game" </dev/null >/dev/null
done
