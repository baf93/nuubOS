#!/bin/bash
# nuubOS launcher for a Pocket Native game, in place of the kit's engine/run
# (which stops EmulationStation, switches VTs and sets clocks: nuubOS's
# session does that part). Run by nuubos-portsd in the ports sandbox:
#   $1     /game/<Game>.sh, a launcher the kit wrote ("exec .../engine/run <title id>")
#   /game  the kit's "Pocket Native" folder (read-only: engine, games, roms)
#   /saves this system's save folder of the profile, /config its appdata (HOME)
launcher="$1"
root="$(dirname "$launcher")"
engine="$root/engine"
[ -x "$engine/pocket-native" ] || { echo "no Pocket Native engine in $root" >&2; exit 2; }
id="$(grep -oE 'engine/run"? +[0-9A-Fa-f]{16}' "$launcher" | grep -oE '[0-9A-Fa-f]{16}$' | head -n1)"
[ -n "$id" ] || { echo "not a Pocket Native launcher: $launcher" >&2; exit 2; }
game="$root/games/$id"
rom="$root/roms/$id.3ds"
[ -f "$game/title.so" ] && [ -f "$rom" ] || { echo "game $id is not built in $root" >&2; exit 2; }

# Saves, settings and logs belong to the profile, never to the kit's folder.
data="${NUUBOS_SAVES:-/saves}/$id"
config="${NUUBOS_CONFIG:-/config}"
mkdir -p "$data" "$config"
# The game's Video Driver (nuubOS Game Settings, NUUBOS_VIDEO gl|vulkan)
# goes into Pocket Native's own setting, so its menu shows the same;
# unset (Auto) leaves what the user chose there.
case "$NUUBOS_VIDEO" in
gl|vulkan)
	want=gles; [ "$NUUBOS_VIDEO" = vulkan ] && want=vulkan
	settings="$config/settings.toml"
	{
		echo "renderer = \"$want\""
		if [ -f "$settings" ]; then grep -v '^renderer *=' "$settings"; fi
	} > "$settings.new" && mv "$settings.new" "$settings"
	;;
esac
# nuubOS defaults, written once per profile so the user's later choices
# in Pocket Native's menu stay (2026-12-22, CubeXX, Mario Kart 7): a 60 fps
# cap instead of the 30 it picks on a "small" device (<6.5 GB of RAM); the
# H700 holds ~58.5 fps in OpenGL ES with less input lag.
marker="$config/.nuubos-defaults-1"
if [ ! -e "$marker" ]; then
	settings="$config/settings.toml"
	{
		echo "frame_cap = 60"
		if [ -f "$settings" ]; then grep -v '^frame_cap *=' "$settings"; fi
	} > "$settings.new" && mv "$settings.new" "$settings" && : > "$marker"
fi
# Vulkan with nuubOS's driver, not the one in the kit: faster on this GPU
# (Mesa patches 0024-0027; docs/dev/emulation.md, 2027-01-01). Compile once:
# a game's first start prepares its shaders in a quarter of the time. A
# console without our driver keeps the kit's.
if ls /usr/share/vulkan/icd.d/panfrost*.json >/dev/null 2>&1; then
	export ZAKURO_VULKAN_DRIVER=system PAN_I_WANT_A_BROKEN_VULKAN_DRIVER=1 \
		PANVK_CPU_INDEX_BOUNDS=1 PANVK_COMPILE_ONCE=1
	# Vulkan is the default (user, 2027-01-01), written once per profile;
	# a renderer already chosen, here or in Pocket Native's menu, stays.
	marker="$config/.nuubos-defaults-2"
	settings="$config/settings.toml"
	if [ ! -e "$marker" ]; then
		if grep -q '^renderer *=' "$settings" 2>/dev/null; then
			: > "$marker"
		else
			{
				echo 'renderer = "vulkan"'
				if [ -f "$settings" ]; then cat "$settings"; fi
			} > "$settings.new" && mv "$settings.new" "$settings" && : > "$marker"
		fi
	fi
fi
# The caches in the console's emulator cache (every profile's): Pocket
# Native's program binaries ($XDG_CACHE_HOME/zakuro) and Mesa's shader
# cache ($XDG_CACHE_HOME/mesa_shader_cache). A game's ~1400 programs
# build once per console, not once per profile.
if [ -n "$NUUBOS_CACHE" ]; then
	export XDG_CACHE_HOME="$NUUBOS_CACHE"
	mkdir -p "$XDG_CACHE_HOME"
fi
# Mesa's commit-first swap (nuubOS patch 0007, as emud does for the light
# systems): about a frame less of input latency.
export NUUBOS_SWAP_WAIT_AFTER=1
export ZAKURO_FAST=1 ZAKURO_KMS=1 ZAKURO_ROOT="$root" ZAKURO_DATA="$data" \
	ZAKURO_RECOMPILED="$game/title.so" ZAKURO_SHADER_MANIFEST="$data/shaders.txt" \
	ZAKURO_VERTEX_LIST="$game/vertex/vertex.txt"
export POCKET_NATIVE_TITLES="$engine/titles" POCKET_NATIVE_POWER="$engine/power" \
	POCKET_NATIVE_CONFIG="$config"
[ -f "$data/drops.txt" ] && export ZAKURO_DROP_DRAWS="$(cat "$data/drops.txt")"

cd "$game" || exit 2
while true; do
	"$engine/pocket-native" "$rom" > "$data/log.txt" 2>&1
	status=$?
	# 3: the game's menu asked for a reset
	[ $status -eq 3 ] || break
done
exit $status
