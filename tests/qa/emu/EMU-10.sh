# title: Nintendo 3DS through Pocket Native: nuubOS's emulator definition, a user-built game launches in the ports sandbox with the game's Video Driver, commit-first swap and the profile's folders, quits clean (QA profile)
# level: nightly
# layer: D
# needs: qa-profile
# covers: system:3ds
# timeout: 180
# 2026-12-22 (open-items 4.13). Pocket Native is never shipped: the launch
# part runs only when the console has a game the user built with the kit
# (roms/3ds/<kit folder>/<Game>.sh); the static part always runs.
qa_require_idle
portsd_idle() { remote 'nuubos-portsctl status' | grep -qx state=idle; }
no_engine() { ! remote 'pidof pocket-native' >/dev/null; }
has() { printf '%s\n' "$1" | grep -q "$2"; }
check "manifest and launcher in the image" remote 'test -f /usr/share/nuubos/emulators/pocketnative/emulator.conf && test -x /usr/share/nuubos/emulators/pocketnative/launch.sh'
check "manifest: 3DS, OpenGL ES by default" remote 'grep -qx "SYSTEMS=3ds" /usr/share/nuubos/emulators/pocketnative/emulator.conf && grep -qx "VIDEO=gl" /usr/share/nuubos/emulators/pocketnative/emulator.conf'
check "system 3ds in the registry" remote 'grep -q "^3ds|Nintendo 3DS|3ds|sh|" /usr/share/nuubos/systems.conf'
game="$(remote 'nuubos-libraryctl games system:3ds' | sed -n 's/^game=//p' | head -n1 | cut -f1)"
[ -n "$game" ] || { qa_log "no Pocket Native game on this console: launch not checked"; qa_done; }
check "portsd idle" portsd_idle
gs="$(remote "nuubos-emuctl game-settings $game 3ds")"
check "Pocket Native is the 3DS emulator" test "$(printf '%s\n' "$gs" | kv core_default)" = user_pocketnative
check "Video Driver offered" has "$gs" '^video_supported=1$'
check "Video Driver Auto = OpenGL ES" has "$gs" '^video_default=gl$'
qa_restore "nuubos-portsctl status | grep -qx session_app=user_pocketnative && nuubos-portsctl quit; nuubos-emuctl game-reset $game >/dev/null; true"
remote "nuubos-emuctl game-reset $game" >/dev/null
remote "nuubos-emuctl game-set $game 3ds video gl" >/dev/null
check "launch" test "$(remote "nuubos-emuctl launch $game new")" = OK
for _ in $(seq 1 20); do remote 'pidof pocket-native' >/dev/null && break; sleep 1; done
st="$(remote 'nuubos-portsctl status')"
check "an emulator session of portsd" has "$st" '^session=emulator$'
check "its emulator is Pocket Native" has "$st" '^session_app=user_pocketnative$'
check "play time for the game" has "$st" "^session_game=$game\$"
check "emud stays idle" qa_idle
envs="$(remote 'p=$(pidof pocket-native); tr "\0" "\n" < /proc/$p/environ')"
check "commit-first swap in its env" has "$envs" '^NUUBOS_SWAP_WAIT_AFTER=1$'
check "the game's Video Driver in its env" has "$envs" '^NUUBOS_VIDEO=gl$'
check "it reads nuubOS's battery level, not the gauge's (report 2026-12-27)" remote 'test "$(cat /proc/$(pidof pocket-native)/root/sys/class/power_supply/axp20x-battery/capacity)" = "$(sed -n s/^BATTERY_PERCENT=//p /run/nuubos/statusd.state)"'
check "saves in the profile, never in the kit folder" has "$envs" '^ZAKURO_DATA=/saves/'
check "caches shared by every profile" has "$envs" '^XDG_CACHE_HOME=/cache$'
check "Pocket Native's program cache is filled" remote 'test -n "$(find /userdata/cache/emulators/pocketnative/zakuro -type f 2>/dev/null | head -n 1)"'
check "Mesa's shader cache is filled" remote 'test -n "$(find /userdata/cache/emulators/pocketnative/mesa_shader_cache_db -name mesa_cache.db -size +0 2>/dev/null | head -n 1)"'
profile="$(qa_profile_id)"
check "Video Driver written into Pocket Native's settings" remote "grep -qx 'renderer = \"gles\"' /userdata/users/$profile/appdata/user_pocketnative/settings.toml"
check "60 fps cap default written once" remote "test -e /userdata/users/$profile/appdata/user_pocketnative/.nuubos-defaults-1"
sleep 5
check "draws with OpenGL ES" remote "grep -q 'drawing with OpenGL ES' /userdata/users/$profile/saves/3ds/*/log.txt"
check "kit folder untouched by the session (read-only)" remote "! find /userdata/roms/3ds -newer /usr/share/nuubos/emulators/pocketnative/launch.sh -path '*/saves/*' -name log.txt | grep -q ."
remote 'nuubos-portsctl quit' >/dev/null
for _ in $(seq 1 20); do remote 'nuubos-portsctl status' | grep -qx state=idle && break; sleep 1; done
check "quit clean" portsd_idle
check "no engine left" no_engine
qa_done
