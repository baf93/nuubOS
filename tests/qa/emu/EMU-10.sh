# title: Nintendo 3DS through Pocket Native: nuubOS's emulator definition, a user-built game launches in the ports sandbox with the game's Video Driver, commit-first swap and the profile's folders, quits clean (QA profile)
# level: nightly
# layer: D
# needs: qa-profile qa-sock
# covers: system:3ds
# timeout: 300
# 2026-12-22 (open-items 4.13). Pocket Native is never shipped: the launch
# part runs only when the console has a game the user built with the kit
# (roms/3ds/<kit folder>/<Game>.sh); the static part always runs.
qa_needs qa-sock
qa_require_idle
portsd_idle() { remote 'nuubos-portsctl status' | grep -qx state=idle; }
no_engine() { ! remote 'pidof pocket-native' >/dev/null; }
has() { printf '%s\n' "$1" | grep -q "$2"; }
check "manifest and launcher in the image" remote 'test -f /usr/share/nuubos/emulators/pocketnative/emulator.conf && test -x /usr/share/nuubos/emulators/pocketnative/launch.sh'
check "manifest: 3DS, Vulkan by default" remote 'grep -qx "SYSTEMS=3ds" /usr/share/nuubos/emulators/pocketnative/emulator.conf && grep -qx "VIDEO=vulkan" /usr/share/nuubos/emulators/pocketnative/emulator.conf'
check "system 3ds in the registry" remote 'grep -q "^3ds|Nintendo 3DS|3ds|sh|" /usr/share/nuubos/systems.conf'
game="$(remote 'nuubos-libraryctl games system:3ds' | sed -n 's/^game=//p' | head -n1 | cut -f1)"
[ -n "$game" ] || { qa_log "no Pocket Native game on this console: launch not checked"; qa_done; }
check "portsd idle" portsd_idle
# a profile that never chose a renderer, as a new user's
profile="$(qa_profile_id)"
fresh() { remote "cd /userdata/users/$profile/appdata/user_pocketnative 2>/dev/null && rm -f .nuubos-defaults-2 && { [ ! -f settings.toml ] || sed -i '/^renderer *=/d' settings.toml; }; true"; }
remote "nuubos-emuctl game-reset $game" >/dev/null
fresh
gs="$(remote "nuubos-emuctl game-settings $game 3ds")"
check "Pocket Native is the 3DS emulator" test "$(printf '%s\n' "$gs" | kv core_default)" = user_pocketnative
check "Video Driver offered" has "$gs" '^video_supported=1$'
check "Video Driver Auto = Vulkan" has "$gs" '^video_default=vulkan$'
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
# Its own menu without sticks (Discord, 2027-01-01): the rows a port has.
check "Game Menu offered (GAME_MENU=1)" has "$st" '^game_menu=1$'
pads() { qsock inputd STATUS | kv menu_key; }
wait_key() { local i; for i in $(seq 1 10); do [ "$(pads)" = "$1" ] && return 0; sleep 0.5; done; return 1; }
was="$(printf '%s\n' "$st" | kv menu_key)"
check "Hold Menu for Quick Menu on" test "$(qsock portsd 'MENU_KEY\t1')" = OK
check "Menu is the game's" wait_key game
check "and off" test "$(qsock portsd 'MENU_KEY\t0')" = OK
check "Menu is the Quick Menu's" wait_key system
[ "$was" = 1 ] && qsock portsd 'MENU_KEY\t1' >/dev/null
check "the Game Menu row's press is taken" test "$(qsock portsd GAME_MENU)" = OK
envs="$(remote 'p=$(pidof pocket-native); tr "\0" "\n" < /proc/$p/environ')"
check "commit-first swap in its env" has "$envs" '^NUUBOS_SWAP_WAIT_AFTER=1$'
check "the game's Video Driver in its env" has "$envs" '^NUUBOS_VIDEO=gl$'
check "it reads nuubOS's battery level, not the gauge's (report 2026-12-27)" remote 'test "$(cat /proc/$(pidof pocket-native)/root/sys/class/power_supply/axp20x-battery/capacity)" = "$(sed -n s/^BATTERY_PERCENT=//p /run/nuubos/statusd.state)"'
check "nuubOS's Vulkan driver in its env" has "$envs" '^ZAKURO_VULKAN_DRIVER=system$'
check "its shaders compiled once" has "$envs" '^PANVK_COMPILE_ONCE=1$'
check "saves in the profile, never in the kit folder" has "$envs" '^ZAKURO_DATA=/saves/'
check "caches shared by every profile" has "$envs" '^XDG_CACHE_HOME=/cache$'
check "Pocket Native's program cache is filled" remote 'test -n "$(find /userdata/cache/emulators/pocketnative/zakuro -type f 2>/dev/null | head -n 1)"'
check "Mesa's shader cache is filled" remote 'test -n "$(find /userdata/cache/emulators/pocketnative/mesa_shader_cache_db -name mesa_cache.db -size +0 2>/dev/null | head -n 1)"'
check "Video Driver written into Pocket Native's settings" remote "grep -qx 'renderer = \"gles\"' /userdata/users/$profile/appdata/user_pocketnative/settings.toml"
check "60 fps cap default written once" remote "test -e /userdata/users/$profile/appdata/user_pocketnative/.nuubos-defaults-1"
sleep 5
check "draws with OpenGL ES" remote "grep -q 'drawing with OpenGL ES' /userdata/users/$profile/saves/3ds/*/log.txt"
check "kit folder untouched by the session (read-only)" remote "! find /userdata/roms/3ds -newer /usr/share/nuubos/emulators/pocketnative/launch.sh -path '*/saves/*' -name log.txt | grep -q ."
remote 'nuubos-portsctl quit' >/dev/null
for _ in $(seq 1 20); do remote 'nuubos-portsctl status' | grep -qx state=idle && break; sleep 1; done
check "quit clean" portsd_idle
check "no engine left" no_engine
# Vulkan with our driver (2027-01-01: the 3DS's 16-bit colours with alpha had
# no format in Mesa, the GPU stopped and half of the picture was missing).
faults() { remote 'dmesg | grep -c "js fault"; true'; }
before="$(faults)"
remote "nuubos-emuctl game-reset $game" >/dev/null
fresh
check "launch with Auto" test "$(remote "nuubos-emuctl launch $game new")" = OK
# this session's log is the last one written
log="\$(ls -t /userdata/users/$profile/saves/3ds/*/log.txt | head -n 1)"
# the first time the game's shaders are prepared (26 s for a large game)
for _ in $(seq 1 60); do remote "grep -q 'drawing with Vulkan' $log" && break; sleep 1; done
check "Auto draws with Vulkan" remote "grep -q 'drawing with Vulkan' $log"
check "nuubOS's driver is the one loaded" remote 'grep -q "/usr/lib/libvulkan_panfrost.so" /proc/$(pidof pocket-native)/maps'
sleep 20
check "still running" remote 'pidof pocket-native >/dev/null'
check "no GPU fault" test "$(faults)" = "$before"
remote 'nuubos-portsctl quit' >/dev/null
for _ in $(seq 1 20); do portsd_idle && break; sleep 1; done
check "quit clean after Vulkan" portsd_idle
qa_done
