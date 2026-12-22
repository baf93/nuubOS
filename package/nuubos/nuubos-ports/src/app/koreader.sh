#!/bin/sh
# KOReader in the portsd sandbox (koreader.app): the downloaded release at
# /app (read-only), /books (the books folder, writable), /config (the
# active profile's appdata/koreader: settings, reading progress, history).
cd /app || exit 1
export KO_MULTIUSER=1 KO_HOME=/config XDG_DOCUMENTS_DIR=/books
# No touch screen: the D-pad moves a focus, A presses.
export DISABLE_TOUCH=1
export LC_ALL=en_US.UTF-8
export SDL_VIDEODRIVER=wayland
# The window fullscreen from its creation (else a 600x800 window first,
# visible for a moment before labwc makes it fullscreen).
export SDL_FULLSCREEN=1

# KOReader's code of the profile's nuubOS language (portsd).
case "${NUUBOS_LANGUAGE:-en}" in
it) lang=it_IT ;;
ko) lang=ko_KR ;;
nb) lang=nb_NO ;;
nl) lang=nl_NL ;;
pt) lang=pt_PT ;;
pt-br) lang=pt_BR ;;
zh-cn) lang=zh_CN ;;
zh-tw) lang=zh_TW ;;
es-419) lang=es ;;
*) lang="${NUUBOS_LANGUAGE:-en}" ;;
esac

# First start of a profile: open the books folder, keep the reading
# progress in the profile (not next to the books, which every profile
# shares), no quick start guide and no color notice (a color screen).
settings=/config/settings.reader.lua
if [ ! -e "$settings" ]; then
	cat >"$settings" <<LUA
-- we can read Lua syntax here!
return {
    ["color_rendering"] = true,
    ["document_metadata_folder"] = "dir",
    ["home_dir"] = "/books",
    ["language"] = "$lang",
    ["lock_home_folder"] = true,
    ["quickstart_shown_version"] = 9999999999,
    ["start_with"] = "filemanager",
}
LUA
	echo "$lang" >/config/.nuubos-language
fi

# The nuubOS language changed since the last start: KOReader follows it (a
# language chosen in KOReader stays until then).
if [ "$(cat /config/.nuubos-language 2>/dev/null)" != "$lang" ]; then
	if grep -q '^    \["language"\] = ' "$settings"; then
		sed -i "s|^    \\[\"language\"\\] = .*|    [\"language\"] = \"$lang\",|" "$settings"
	else
		sed -i "/^return {\$/a\\    [\"language\"] = \"$lang\"," "$settings"
	fi
	echo "$lang" >/config/.nuubos-language
fi

# nuubOS's plugin (the open book's progress on the LED ring), from the
# image, copied at every start into the profile's plugin folder KOReader
# reads (a copy: USERDATA is exFAT, no symbolic links).
mkdir -p /config/plugins/nuubos.koplugin
cp -f /usr/lib/nuubos/apps/koreader-plugins/nuubos.koplugin/*.lua /config/plugins/nuubos.koplugin/

# 85: KOReader asks for a restart (language, fonts, plugins).
status=85
while [ "$status" -eq 85 ]; do
	./reader.lua
	status=$?
done
exit "$status"
