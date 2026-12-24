# External applications (nightly 4, item 4.9, GitHub #36)

An application the user installs (a RomM/Grout save-sync client, a tool, a game launcher) shows up in Home > Applications and runs as a portsd session, like a port: in-game gamepads, Quick Menu pause/quit, the ports sandbox. No PortMaster is involved.

## Files
- Manifest: `/userdata/applications/<anything>.app` (read by libraryd for the card, by portsd for the launch). Lines `KEY=value`, `#` comments.
  - `ID=` required: lowercase letters, digits, `_` and `-`, at most 63 characters, unique (a built-in id such as `files` loses: the system manifest is read first).
  - `NAME=` required for the card (not localized).
  - `ICON=` optional: a path relative to `/userdata/applications`, or absolute (for example `/userdata/apps/<id>/icon.png`). Full-colour PNG/SVG, shown as is (trimmed like PortMaster icons). Without it the card has the gamepad glyph.
  - `ORDER=` optional, default 100 (built-ins use 10-20): position in the row, ties by name.
  - `EXEC=` required to launch: a path inside the app folder, relative, no `..`, characters `A-Za-z0-9._-+/` and space. A `.sh` runs through bash (no exec bit needed); anything else must be executable (aarch64, linked against the image's libraries).
  - `ACCESS=` optional, words separated by space or comma: `roms` (`/userdata/roms` read-only at `/roms`), `roms-rw` (the same, writable), `saves` (the active profile's `saves` and `states`, writable, at `/saves` and `/states`; refused with no active profile), `media` (Music and Videos read-only at `/music`, `/videos`). An unknown word refuses the launch: a manifest written for a newer nuubOS does not silently get less than it asked.
- App folder: `/userdata/apps/<ID>` (must be a real directory, not a link), read-write at `/app` in the sandbox, `HOME=/app`, working directory `/app`.
- New or changed manifests appear after a library rescan (Settings > Library rescan, `nuubos-libraryctl scan`, or a restart).

## Sandbox (same as ports, portsd `sandbox_exec`)
Own user and PID namespace, cgroup (OOM group, freeze on pause, kill on quit), system read-only, reduced `/etc` (no secrets), GPU, input, uinput, Wayland (`wayland-0`, fullscreen by the `nuubos-port` app id), PipeWire, network. Not visible: the rest of `/userdata`, `/state`, other profiles. The ports mount helper socket is not bound for apps (no squashfs runtimes). Environment: `NUUBOS_APP`, and with the access `NUUBOS_ROMS=/roms`, `NUUBOS_PROFILE=<user id>`, `NUUBOS_SAVES=/saves`, `NUUBOS_STATES=/states`; SDL on Wayland, `SDL_JOYSTICK_HIDAPI=0`; no `BASH_ENV` (the PortMaster fixes are for ports only).

## Launch path
Home card (key = app id, not a built-in) -> `LAUNCH_APP\t<id>` to portsd (`nuubos-portsctl launch-app ID`). Replies: `ERR busy` (a session runs; Home does nothing), `ERR app` (unknown id, no EXEC: Home shows string 411), `ERR exec`, `ERR access`, `ERR user`, `ERR sandbox` (no cgroup) -> Home shows 1571 "The application could not be started"; the reason is in the system log (`portsd: launch of app <id> refused: <reason>`). The manifest is checked before the cgroup, so the host test (`tests/qa/host/d_portsd.py`) sees every refusal; the real launch is checked on the console.

## Checked (CubeXX, 2026-12-20)
Temporary QA profile: a test app running mpv on a video fullscreen, started from the Home card and with portsctl, quit by `portsctl quit`; inside the sandbox `/app` writable, `/roms` read-only, `/saves` and `/states` writable, no `/userdata`, `/state` or `/etc/shadow`; every refusal above.

## Third-party applications of the image (KOReader, 4.14, 2026-12-22)
User decisions 2026-12-22: the EPUB reader is KOReader (AGPL-3.0), not our own; downloaded on first use (the image ships no copy); shown under its own name like Steam Link and Moonlight ("non voglio nascondere che è un app di terze parti"); books in `/userdata/books`, uploaded with the web interface's Files page too.
- System manifest `/usr/share/nuubos/applications/koreader.app` (package nuubos-ports, `src/app/`): `GET=github:<owner/repo>:<asset glob>:<folder in the archive>` names the official release; `EXEC=` may be absolute only in a system manifest and only under `/usr/lib/nuubos/` (the image's launcher `apps/koreader.sh`). The icon is our own artwork (not KOReader's logo), like Steam Link's.
- `nuubos-app-get` (`src/app-get.py`, host test `tests/app-get.py`): `check <repo> <glob>` -> `@latest <tag>`; `install <repo> <glob> <folder> <root>` -> `@progress N`, `@done <tag>`; `remove <root>`; errors `@error network|space|archive|checksum|write`. GitHub releases API, the asset's `digest` (sha256) is required and checked; only members under the folder, no links, no `..`; staged in `<parent>/.<id>.staging`, swapped through `.<id>.old`, `.nuubos-version` = the tag. Download + unpack of KOReader on the CubeXX: 27 s, 92 MB (217 MB on the exFAT card's 128 KB clusters).
- portsd: `APP_CHECK|APP_INSTALL|APP_CANCEL|APP_REMOVE <id>` (one app job at a time, refused while that app runs; `nuubos-portsctl app check|install|cancel|remove ID`), snapshot `app_get=<id>\t<installed tag>\t<latest>\t<idle|checking|installing|removing>\t<percent>\t<error>`. `LAUNCH_APP` of one not downloaded: `ERR absent`. Its `/app` is read-only (only nuubOS updates it). After an install with ACCESS `books` portsd makes `/userdata/books` (web uploads before the first start).
- ACCESS words added: `books` (`/userdata/books` writable at `/books`, `NUUBOS_BOOKS`), `config` (the profile's `appdata/<id>` writable at `/config`, `HOME=/config`, `NUUBOS_CONFIG`, `NUUBOS_PROFILE`, `NUUBOS_LANGUAGE` from `/state/users/<id>/localization.conf`). Every app now gets `SDL_GAMECONTROLLERCONFIG` (the inputd mapping), as emulators.
- Home: `getappui.rs`, the AppPage at settings-view 74 (`getapp-active`): Download / progress + cancel / Open, Update or Check, Remove (second press); a check at every page open. Strings 1585-1593 (generic `{0}` = app name).
- KOReader launcher: `KO_MULTIUSER=1 KO_HOME=/config XDG_DOCUMENTS_DIR=/books DISABLE_TOUCH=1 SDL_FULLSCREEN=1` (without the last one KOReader makes a 600x800 window first, seen for a moment before labwc makes it fullscreen: user 2026-12-22) (KOReader's "Desktop" device: no OTA updater, D-pad focus, its own gamepad mapping through SDL3: A press, B back, Start menu, L/R pages), restarts on exit code 85. First start of a profile writes `settings.reader.lua`: home `/books` locked, file browser first, `document_metadata_folder = "dir"` (progress in the profile, not in `.sdr` folders next to the shared books), no quick start guide, no color notice, the language. The language follows the nuubOS language when that changes (`/config/.nuubos-language`), so a language picked inside KOReader stays until then.

- A/B swap (user 2026-12-24: "koreader non sta gestendo correttamente l'inversione di a/b"): KOReader's SDL3 gamepad maps the south button to Press and east to Back whatever the profile says. portsd gives every app `NUUBOS_CONFIRM` (`east` when the profile's `nuubos-input.conf` has `menu_confirm=305`, else `south`); `nuubos.koplugin` (required by PluginLoader at start, before any input) swaps `device/sdl/gamepad` `button_key_names[0]`/`[1]` once when it is `east`.
- Reading progress on the LED ring (user request 2026-12-22): every app has `/status` (`NUUBOS_STATUS`, `/run/nuubos/app-status`, emptied by portsd at each session start and end). A `progress` file there (0..1000, written atomically) is shown by lightingd as the Media gauge (accent colour, still; same per-user Media option; music/video playback wins; tasks over it). Our KOReader plugin `nuubos.koplugin` (`/usr/lib/nuubos/apps/koreader-plugins/`, copied into `/config/plugins` by the launcher at each start (USERDATA is exFAT: no symlinks), its name localized from `NUUBOS_LANGUAGE`) writes it at every page (`paging`/`rolling:getLastPercent()`) and removes it when the book closes.

## User emulators
Same sandbox and session, launched by emud for a library game (`LAUNCH_EMULATOR`): docs/dev/emulation.md "Standalone emulators".

## Not done
- Syncthing: an app that syncs saves (RomM/Grout) and Syncthing on the same folder are not coordinated; the user picks one per folder.
- No installer, no store for user apps: the user copies the folder and the manifest (wiki "External Applications"). The image's own downloads (GET=) are only for applications nuubOS names.

## DraStic (planned for 1.2, user 2026-12-24; nothing written yet)
- Wanted on H700 (64-bit build) and on the Miyoo Mini Flip (32-bit build), where melonDS is expected to be too slow (not measured). melonDS stays the default.
- Closed source, free of charge since March 2024, no redistribution licence found. No official Linux ARM download found either (2026-12-24: drastic-ds.com answered with an empty page). So the image ships no copy and `GET=` is not used, unless an official source turns up: the user copies the files to the card or uploads them in the web admin, like BIOS files, and nuubOS then offers DraStic among the DS emulators.
- Ours to write: the launcher (screen, buttons, saves in the profile, Quick Menu pause/quit at least). We cannot patch it: states and options from the Quick Menu are to be checked. A community project with hook libraries for H700 (Knulli): github.com/trngaje/advanced_drastic (licence and contents not checked).
- First on the Mini Flip: measure PS1 with our core, and DS with melonDS against DraStic.
