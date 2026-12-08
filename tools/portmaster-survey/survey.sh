#!/bin/bash
# Console side of the PortMaster catalogue survey (development only; started
# by tools/portmaster-survey/run.sh, docs/dev/emulation.md "PortMaster
# catalogue survey"). Works in /userdata/.pmsurvey:
#   manifest.tsv  name url md5 script items(|) runtimes(,) arch reqs  (one port per line; empty = -)
#   runtimes.tsv  file url md5                                         (PortMaster runtimes)
#   results.tsv   name arch runtimes launch ended shot1 shot2         (appended; resumable)
#   shots/<name>.{1,2}.ppm, logs/<name>.{portsd,game}.log
# Per port: install (extract the zip into the ports folder), launch through
# portsd, screen 15 s and 40 s after the launch, quit, logs, remove the port.
# Runs in a temporary QA profile with the speaker muted; at the end (or with
# /userdata/.pmsurvey/stop) every change is undone: profile, volume, the
# runtimes and the 32-bit runtime it downloaded, new files in the ports' HOME.
# /userdata/.pmsurvey/pause ends it after the current port like stop but
# keeps the results, the downloaded runtimes and the baseline (baseline.env,
# libs.before, home.before): started again, it goes on with the next port
# and the final cleanup still restores the state from before the first run.
set -u
D=/userdata/.pmsurvey
P=/userdata/roms/ports
LIBS=$P/PortMaster/libs
cd "$D" || exit 1
mkdir -p zips shots logs
kv() { sed -n "s/^$1=//p" | head -n 1; }
log() { echo "$(date +%T) $*"; }

dl() { # url md5 dest
	python3 -I - "$1" "$2" "$3" <<'EOF'
import hashlib, os, sys, urllib.request
url, md5, dest = sys.argv[1:]
h = hashlib.md5()
with urllib.request.urlopen(url, timeout=60) as r, open(dest + ".part", "wb") as f:
    while b := r.read(1 << 20):
        h.update(b); f.write(b)
if md5 and h.hexdigest() != md5:
    os.unlink(dest + ".part"); sys.exit("md5 mismatch")
os.rename(dest + ".part", dest)
EOF
}

# --- setup: baseline.env once for the whole survey, setup.env per run ---
if [ ! -f baseline.env ]; then
	echo "armhf=$(nuubos-portsctl status | kv armhf)" > baseline.env
	ls "$LIBS" > libs.before
	(cd "$P/.nuubos/home" && find . -maxdepth 3) | sort > home.before
fi
if [ ! -f setup.env ]; then
	[ "$(nuubos-emuctl status | kv state)" = idle ] || { log "console busy"; exit 1; }
	[ -z "$(nuubos-portsctl status | kv session)" ] || { log "port session running"; exit 1; }
	st="$(nuubos-usersctl status)"
	qa="$(nuubos-usersctl create QA | sed -n 's/^OK //p')"
	[ -n "$qa" ] || { log "QA profile not created"; exit 1; }
	{
		echo "orig=$(kv active <<<"$st")"
		echo "def=$(kv default_user <<<"$st")"
		echo "mode=$(kv login_mode <<<"$st")"
		echo "qa=$qa"
		echo "vol=$(nuubos-audioctl volume speaker | tr -dc 0-9)"
	} > setup.env
fi
. ./baseline.env
. ./setup.env
rm -f pause
PAUSED=0
nuubos-usersctl activate "$qa" >/dev/null
nuubos-audioctl volume speaker 0 >/dev/null

cleanup() {
	log "cleanup"
	kill "$PREFETCH" 2>/dev/null
	nuubos-portsctl quit >/dev/null 2>&1
	for _ in $(seq 1 20); do [ -z "$(nuubos-portsctl status | kv session)" ] && break; sleep 1; done
	rm -rf zips
	if [ "$PAUSED" = 0 ]; then
		for f in $(ls "$LIBS"); do grep -qxF "$f" libs.before || rm -f "$LIBS/$f"; done
		[ "$armhf" = installed ] || nuubos-portsctl armhf remove >/dev/null
		(cd "$P/.nuubos/home" && find . -maxdepth 3) | grep -vxFf home.before |
			while IFS= read -r f; do rm -rf "$P/.nuubos/home/$f"; done
		rm -f baseline.env
	fi
	nuubos-audioctl volume speaker "$vol" >/dev/null
	nuubos-usersctl activate "$orig" >/dev/null
	[ -n "$def" ] && nuubos-usersctl set-default "$def" >/dev/null
	[ -n "$mode" ] && nuubos-usersctl set-login-mode "$mode" >/dev/null
	nuubos-usersctl delete "$qa" >/dev/null
	rm -f setup.env
	[ "$PAUSED" = 1 ] && log "paused: $(wc -l < results.tsv) ports done, $(nuubos-usersctl status | kv active) active" ||
		log "done: $(nuubos-usersctl status | kv active) active"
}
trap cleanup EXIT
trap 'exit 1' INT TERM

# --- runtimes ---
if [ "$(nuubos-portsctl status | kv armhf)" != installed ]; then
	nuubos-portsctl armhf install >/dev/null
	for _ in $(seq 1 600); do
		[ "$(nuubos-portsctl status | kv armhf_job)" = idle ] && break; sleep 2
	done
	log "armhf runtime: $(nuubos-portsctl status | kv armhf)"
fi
while IFS=$'\t' read -r f url md5; do
	[ -f "$LIBS/$f" ] && continue
	dl "$url" "$md5" "$LIBS/$f" && log "runtime $f" || log "runtime $f FAILED"
done < runtimes.tsv

# --- prefetch: at most 3 zips ahead of the port being tried ---
(
	while IFS=$'\t' read -r name url md5 _; do
		grep -q "^$name	" results.tsv 2>/dev/null && continue
		while [ "$(ls zips | grep -c '\.zip$')" -ge 3 ]; do sleep 2; done
		dl "$url" "$md5" "zips/$name.zip" || touch "zips/$name.failed"
	done < manifest.tsv
) &
PREFETCH=$!

shot() { # tag
	./fbshot "shots/$name.$1.ppm" 2>&1 | sed 's/^fbshot //' | tr ' ' '_'
}

while IFS=$'\t' read -r name url md5 script items runtimes arch reqs; do
	[ "$runtimes" = - ] && runtimes=""
	[ -f stop ] && { log "stop file"; break; }
	[ -f pause ] && { log "pause file"; PAUSED=1; break; }
	grep -q "^$name	" results.tsv 2>/dev/null && continue
	IFS='|' read -r -a it <<<"$items"
	pre=0
	for i in "${it[@]}"; do [ -e "$P/$i" ] && pre=1; done
	if [ $pre = 1 ]; then
		printf '%s\t%s\t%s\tpreexisting\t-\t-\t-\n' "$name" "$arch" "$runtimes" >> results.tsv
		continue
	fi
	for _ in $(seq 1 900); do
		[ -f "zips/$name.zip" ] || [ -f "zips/$name.failed" ] && break; sleep 1
	done
	if [ ! -f "zips/$name.zip" ]; then
		rm -f "zips/$name.failed"
		printf '%s\t%s\t%s\tdownload\t-\t-\t-\n' "$name" "$arch" "$runtimes" >> results.tsv
		continue
	fi
	python3 -I -m zipfile -e "zips/$name.zip" "$P" 2>"logs/$name.unzip.log"
	rm -f "zips/$name.zip"
	nuubos-systemctl activity >/dev/null 2>&1
	reply="$(nuubos-portsctl launch "$script" 2>&1 | head -n 1 | tr ' \t' '__')"
	ended=-; s1=-; s2=-
	for t in $(seq 1 40); do
		sleep 1
		if [ -z "$(nuubos-portsctl status | kv session)" ] && [ "$t" -gt 2 ]; then ended=$t; break; fi
		[ "$t" = 15 ] && s1="$(shot 1)"
	done
	[ "$ended" = - ] && s2="$(shot 2)"
	nuubos-portsctl quit >/dev/null 2>&1
	for _ in $(seq 1 20); do [ -z "$(nuubos-portsctl status | kv session)" ] && break; sleep 1; done
	cp /run/nuubos/ports.log "logs/$name.portsd.log" 2>/dev/null
	for i in "${it[@]}"; do
		[ -d "$P/$i" ] && find "$P/$i" -maxdepth 2 -name 'log*.txt' -exec cat {} + > "logs/$name.game.log" 2>/dev/null
	done
	for i in "${it[@]}"; do [ -n "$i" ] && rm -rf "${P:?}/$i"; done
	printf '%s\t%s\t%s\t%s\t%s\t%s\t%s\n' "$name" "$arch" "$runtimes" "$reply" "$ended" "$s1" "$s2" >> results.tsv
	log "$name $reply ended=$ended $s1 $s2"
done < manifest.tsv
