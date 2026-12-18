# title: PGO training of melonDS-nuubOS (manual tool: --only EMU-94 with QA_PGO=<host tar>, never in a level run)
# level: manual
# layer: D
# needs: qa-profile qa-sock sd2
# timeout: 1500
# The instrumented core (NUUBOS_MELONDSDS_PGO=generate build of
# libretro-melondsds from the exported patches only, see emulation.md)
# runs in place of the installed melonDS-nuubOS in the QA profile; each
# game ends with SIGTERM (a normal exit writes the counters); the counters
# go to the host tar $QA_PGO (unpack into package/libretro/
# libretro-melondsds/pgo/). Games missing from the catalog are skipped.
qa_require_idle
[ -n "${QA_PGO:-}" ] || { echo "QA_PGO not set"; qa_done; }
st() { remote 'nuubos-emuctl status'; }
w() { for _ in $(seq 1 "$3"); do [ "$(st | kv "$1")" = "$2" ] && return 0; sleep 1; done; return 1; }
cat_() { remote 'grep -v "^#" /userdata/library/catalog.tsv' | awk -F'\t' -v p="$1" '$2=="nds" && index($0, p) {print $1; exit}'; }

core=/usr/lib/libretro/melonds_nuubos_libretro.so
port="$QA_ROOT/../../output/h700/target/usr/lib/libretro/melonds_nuubos_libretro.so"
orig="$(remote "md5sum $core" | cut -d' ' -f1)"
remote "cp -p $core /userdata/qa-melonds-nuubos-orig.so" || qa_done
qa_restore "cp -p /userdata/qa-melonds-nuubos-orig.so $core && rm -f /userdata/qa-melonds-nuubos-orig.so"
remote "cat > $core.new && chmod 0755 $core.new && mv $core.new $core" < "$port" || qa_done
qa_touched "melonds_nuubos core replaced by the instrumented build for PGO training, then restored"
remote 'rm -rf /tmp/nuubos-pgo'

# play GAME for SECS seconds; with "layouts" the screen layouts cycle meanwhile
play() {
	local g secs="$2"
	g="$(cat_ "$1")"
	[ -n "$g" ] || { qa_log "not in the catalog: $1"; return; }
	remote "nuubos-emuctl launch $g new" >/dev/null
	w state running 60 || { qa_log "$1 did not start"; return; }
	if [ "${3:-}" = layouts ]; then
		for _ in 1 2 3 4; do sleep $(( secs / 5 )); remote 'nuubos-emuctl hotkey screen_layout' >/dev/null; done
		sleep $(( secs / 5 ))
	else
		sleep "$secs"
	fi
	remote 'p=$(pidof retroarch); kill -TERM $p; for i in $(seq 1 40); do [ -d /proc/$p ] || break; sleep 1; done; [ -d /proc/$p ] && echo STILL'
	w state idle 30
	qa_log "$1: $(remote 'ls /tmp/nuubos-pgo 2>/dev/null | wc -l') counter files"
}

play 'Mario Kart DS.nds' 150
play 'New Super Mario Bros.nds' 150 layouts
play 'Pokemon Versione Nera 2.nds' 90
play 'Metroid Prime Hunters.nds' 90
play 'Castlevania - Portrait of Ruin.nds' 90

remote 'tar c -C /tmp nuubos-pgo; rm -rf /tmp/nuubos-pgo' > "$QA_PGO"
check "counters fetched" test -s "$QA_PGO"

remote "cp -p /userdata/qa-melonds-nuubos-orig.so $core && rm -f /userdata/qa-melonds-nuubos-orig.so"
check "original core restored" test "$(remote "md5sum $core" | cut -d' ' -f1)" = "$orig"
qa_done
