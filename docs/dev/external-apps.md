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

## User emulators
Same sandbox and session, launched by emud for a library game (`LAUNCH_EMULATOR`): docs/dev/emulation.md "Standalone emulators".

## Not done
- Syncthing: an app that syncs saves (RomM/Grout) and Syncthing on the same folder are not coordinated; the user picks one per folder.
- No installer, no store: the user copies the folder and the manifest (wiki "External Applications").
