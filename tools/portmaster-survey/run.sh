#!/usr/bin/env bash
# PortMaster catalogue survey (development only; docs/dev/emulation.md
# "PortMaster catalogue survey"). From the repo, with NUUBOS_ASKPASS/PATH of
# the console set:
#   tools/portmaster-survey/run.sh root@IP start [FILTER]   build, push, start
#   tools/portmaster-survey/run.sh root@IP status           progress
#   tools/portmaster-survey/run.sh root@IP pause            stop after the current port, console as before, keep the progress
#   tools/portmaster-survey/run.sh root@IP resume           go on from the next port (same manifest)
#   tools/portmaster-survey/run.sh root@IP stop             stop after the current port (cleans up everything)
#   tools/portmaster-survey/run.sh root@IP fetch            results to output/portmaster-survey/
# start takes the ready-to-run ports of PortMaster's current ports.json
# (FILTER: a Python expression over `a` = the port's attr and `n` = its zip
# name, e.g. "'armhf' in a['arch']"), builds fbshot with the Buildroot cross
# compiler and starts survey.sh on the console with nohup: it creates its own
# QA profile and undoes everything at the end.
set -u
cd "$(dirname "$0")/../.."
T="${1:?target root@IP}"; CMD="${2:?start|status|pause|resume|stop|fetch}"; FILTER="${3:-True}"
D=/userdata/.pmsurvey
W=output/portmaster-survey
r() { ssh -o ConnectTimeout=5 "$T" "$@"; }
mkdir -p "$W"

case "$CMD" in
start)
	docker run --rm --user "$(id -u):$(id -g)" -v "$PWD:/workspace" -w /workspace nuubos-dev:0.5 sh -c '
	output/h700/host/bin/aarch64-buildroot-linux-gnu-gcc -O2 -Wall -Wextra \
	    -I/workspace/output/h700/staging/usr/include/libdrm \
	    -o .cache/nuubos/fbshot tools/portmaster-survey/fbshot.c -ldrm' || exit 1
	curl -sSfL -o "$W/ports.json" \
		https://github.com/PortsMaster/PortMaster-New/releases/latest/download/ports.json || exit 1
	python3 -I - "$W" "$FILTER" <<'EOF' || exit 1
import json, sys
w, flt = sys.argv[1:]
cat = json.load(open(f"{w}/ports.json"))
ports, utils = cat["ports"], cat["utils"]
need = set()
with open(f"{w}/manifest.tsv", "w") as m:
    for n, p in sorted(ports.items()):
        a = p["attr"]
        if not a.get("rtr") or not eval(flt, {}, {"a": a, "n": n}):
            continue
        items = [i for i in p["items"] if "/" not in i.rstrip("/")]
        scripts = [i for i in items if i.endswith(".sh")]
        if not scripts:
            continue
        rts = [r if r.endswith(".squashfs") else r + ".squashfs" for r in a.get("runtime") or []]
        need.update(rts)
        # bash read joins empty tab-separated fields: "-" for empty
        m.write("\t".join(x or "-" for x in [n[:-4], p["source"]["url"], p["source"]["md5"], scripts[0],
                           "|".join(i.rstrip("/") for i in items), ",".join(rts),
                           ",".join(a.get("arch") or []), ",".join(a.get("reqs") or [])]) + "\n")
with open(f"{w}/runtimes.tsv", "w") as rt:
    for r in sorted(need):
        if r in utils:
            rt.write(f"{r}\t{utils[r]['url']}\t{utils[r]['md5']}\n")
print(sum(1 for _ in open(f"{w}/manifest.tsv")), "ports,", len(need), "runtimes")
EOF
	r "mkdir -p $D" || exit 1
	scp -q .cache/nuubos/fbshot tools/portmaster-survey/survey.sh "$W/manifest.tsv" "$W/runtimes.tsv" "$T:$D/" || exit 1
	r "rm -f $D/stop; cd $D && setsid nohup bash survey.sh >> driver.log 2>&1 < /dev/null & echo started"
	;;
pause)
	r "touch $D/pause"
	;;
resume)
	r "pgrep -f '^bash survey.sh' >/dev/null && echo 'still running' && exit 1; exit 0" || exit 1
	scp -q tools/portmaster-survey/survey.sh "$T:$D/" || exit 1
	r "rm -f $D/stop $D/pause; cd $D && setsid nohup bash survey.sh >> driver.log 2>&1 < /dev/null & echo resumed"
	;;
status)
	r "tail -n 5 $D/driver.log; echo; wc -l < $D/results.tsv; wc -l < $D/manifest.tsv"
	;;
stop)
	r "touch $D/stop"
	;;
fetch)
	scp -q -r "$T:$D/results.tsv" "$T:$D/driver.log" "$T:$D/shots" "$T:$D/logs" "$W/"
	echo "$W"
	;;
esac
