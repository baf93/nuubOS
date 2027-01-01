# QA and regression tests

Design started 2026-11-30 (user: "a test suite worthy of the name, to stop breaking things at every release"). Where and how it runs (CI, a LAN box, the maintainer PC) is decided later; this file fixes WHAT is tested, at which release level, and the safety rules. Status per test in the catalogue (`todo` / `wip` / `done`).

## Why (regressions that reached users)
| Release | Regression | Caught by (this suite) |
|---|---|---|
| RC4 | RG35XX Plus black screen after the OTA (one-off, cause unknown) | OTA-3 OTA from the previous release on every device |
| RC5 | Wi-Fi dead on the RG34XX SP (kernel SDIO SDR50) | NET-1..3 on every board family, KER-2 |
| RC5 | Consoles saw no update while SourceForge answered 404 (client counted it as an answer) | OTA-1 live check of every channel, host `sources.sh` |
| RC5 | Scraper session ends at the first source failure | SCR-1 host test with failing sources (now in scraper.py) |
| RC6? | "Web Administration no longer works" (Discord 2026-11-29, under investigation) | WEB-1..4 |
| RC6 | SourceForge serves everything from master.dl at ~80 KB/s (OTA ~1.5 h) | OTA-2 download speed budget |

## Release levels
Each level includes the one below. Times are targets for one device.
- **nightly** (~10 min, automatic, gate before a nightly is published): the build is sane, the console boots clean, the core services and the main user paths work. Host + image + device smoke on ONE device (CubeXX).
- **rc** (~1 h per device, automatic + a short manual list, gate before an RC): every area's important paths, OTA from the previous release, all main emulators, sleep/wake, every Tested device (RG40XX-V, CubeXX, RG35XX Pro).
- **stable** (several hours + a manual pass, gate before X.Y.Z): everything, soak and stress, every resolution (640x480, 720x720, 720x480, 1080p HDMI), fresh flash + first setup, rollback, community/Thiago devices (RG SP, RG34XX SP) for the "Community tested" boards.

## Layers
- **H** host tests: the package tests (`package/nuubos/*/tests/`, 27 today) + `cargo test`, run in the `nuubos-dev:0.5` container. No device.
- **I** image checks: static checks on `output/h700/` after the build (kernel config, rootfs contents, strings, sizes, signatures). No device.
- **D** device tests: shell over SSH on a real console, through the runner (below). Read-mostly; anything they change is restored.
- **U** UI tests: `tools/ui-shot` golden images on the host; on the device `uinput-nav` input + `drm-grab` screen captures.
- **M** manual checklist: what needs hands and eyes (buttons, lid, rumble, LEDs, HDMI plug, headphones, picture quality). Printed by the runner as a checklist in the report.

## Safety rules (every D/U test)

- (2026-12-29) `qa_profile_ensure` before EVERY test with `needs: qa-profile`: a restart (WEB-3, BOOT-8) starts in the default profile, and the RC1 run went on in the user's own: three games launched and saved there (six new files, removed; nothing overwritten, shown by md5). The tests' own guard did not help because `check ... || qa_done` never stopped (`check` always returned 0): it returns 1 now. After a run compare the user's `saves` and `states` (md5) with before.
The test consoles are also used to play (the RG40XX-V is Eli's console). The runner enforces:
1. **Idle gate**: `nuubos-emuctl status` = `state=idle` before the run and before every test that launches or restarts anything; abort otherwise. Never quit or kill a session the runner did not start (pid check).
2. **QA profile**: launches, states, favorites and history happen ONLY in a temporary profile "QA" that the runner creates and activates at the start, and at the end it reactivates the user's profile and deletes QA (trap on exit and on Ctrl+C). The user's `/userdata/users/<id>/` is never written. The QA profile has no Syncthing.
3. **Shared data stays untouched**: no new ROMs, no scans that add or drop catalog entries, no scraping on the device (metadata/covers are shared): those areas are host-tested; on the device only read-only checks (catalog line count and checksum before = after).
4. **Settings restored**: every setting a test changes (web on/off, SMB, volume, brightness, Wi-Fi) is read first and written back in a trap, single keys only (never restore a whole file).
5. **No outward actions**: no GitHub/SourceForge/Discord writes, no account sign-ins with real credentials.
6. **Battery**: abort under 30 % (and the OTA tests need what the updater needs).
7. **Report what was touched**: the report lists every user-visible change made and restored.

## Runner
- `tests/qa/run.sh --level nightly|rc|stable [--target root@IP] [--profile rg40xx-v|rgcubexx|rg35xx-pro] [--only ID,...] [--list] [--host-only]`; profiles reuse `tests/platform/profiles/*.conf`.
- Tests are files `tests/qa/<area>/<ID>.sh` with a header (`# level: nightly`, `# layer: D`, `# needs: wifi|hdmi|sd2|battery|clamshell`, `# changes: web,qa-profile`); a missing need = SKIP with the reason, never a silent pass.
- Output: TAP-like lines on the terminal, report `output/qa/<UTC>-<device>-<level>/report.md` (+ logs, captures, dmesg) with PASS/FAIL/SKIP per test, the device, version and build, and the manual checklist to tick for rc/stable.
- Helpers in `tests/qa/lib/`: `qa.sh` (one SSH master connection per run, `remote`/`remote_sh`, `check`, `qa_needs`, `qa_restore` = console commands the runner runs after the test even on failure/timeout, `qa_touched` = line in the report, `qa_secret` = device credential kept in a 0600 file of the run and deleted at the end, `web_on`/`web_login`/`web_curl`), `profile.sh` (QA profile: `usersctl create QA` + `activate`, teardown reactivates the user's profile, puts back default user and login mode, `delete` and checks `/userdata/users/<qa>` is gone; also run from the EXIT trap).
- Device profiles `tests/qa/profiles/<device>.conf`: default target, fixed capabilities, processes and sockets that must exist, EMU smoke systems. CubeXX and RG35XX Pro files are derived from the RG40XX-V one: verify their process lists on the devices.
- Expectations under `tests/qa/expect/` (cores list, kernel options): a change there is a reviewed decision. `tests/qa/manual/{rc,stable}.md` are appended to the report.
- Maintainer's consoles are password-only: `NUUBOS_ASKPASS=~/.config/nuubos-dev/askpass-43 NUUBOS_QA_SSH=~/.config/nuubos-dev/ssh tests/qa/run.sh --level nightly --profile rg40xx-v`.

## Status (2026-11-30)
- Done and run on the RG40XX-V: IMG-1, IMG-2 (only packages enabled in `output/h700/.config`), KER-1, L10N-1, HOST-1, BOOT-1..3, KER-2 (device: `mmc1: new high speed SDIO card` in dmesg; on RC5 it fails with "UHS-I speed SDR50", the RC5 regression), NET-1, NET-2, SSH-1, WEB-1, WEB-2, OTA-1, BT-1 (sysfs + daemons: `bluetoothctl` prints nothing without a tty), SMB-1, STO-1, EMU-1 (written, first run in the QA profile on RC6).
- RC5 baseline on the RG40XX-V (2026-11-30): every nightly device test passes (web too), KER-2 fails as expected.
- HOST-1 first run: 24/26; `scraper.py` failed "libraryd shows metadata + cover" (a race in the test: libraryd adds the cover ~0.1 s after the job; fixed with a wait, it fails before 9e440ad too), `cast.py` needs `NUUBOS_CAST_SESSION` (a host build of nuubos-cast-session: build it in the container; SKIP until then).
- Next: UI-1 (needs uinput-nav/drm-grab on the console: in the image or pushed by the runner to /tmp), HOST-2/3 (cargo test, ui-shot goldens), OTA-3 with the release key, PWR-1 (only on a dev console: a HyperSleep wake needs the power key), DIAG-1 (no CLI to create the report yet: find what the UI calls).

- Themes: `ui_pad_start` chooses the theme nuubOS for the test (key paths differ on a Home of the theme's own) and puts the profile's back; `ui_theme ID [MOOD]` for another one, `QA_THEME_KEEP=1` to leave it.
- Minimal stack (branch `minimal-stack`, written 2026-12-24, never run on a console): MIN-1 (Home: one process, no Mesa, memory, wakeups, planes), MIN-2 (a game: memory given back, fps, menu over it, Home back), MIN-3 rc (three crashes -> labwc -> back), MIN-4 rc (scrolling at 60). They skip on labwc. `ui_direct`, `qm_pid`, `ui_compositor` in `lib/ui.sh`: the other UI tests run on both stacks; `ui_shot` uses `nuubos-screenshot` there, because the menu has its own plane. Budgets: `QA_DIRECT_HOME_MB` (33, lower it with each gain), `QA_DIRECT_GAME_MB` (21), `QA_DIRECT_WAKES` (15), first guesses from the PC.
- `game-settings.py` failed about once in twelve under load (2026-12-24): emud's child still had emud's SIGTERM handler until its exec, so a game closed at once after its launch was not stopped (`fork_child()`); the rest were half-written files of the fake emulators, now renamed into place. 60 runs, 12 at a time: 0 failures (36 more with the no-GPU checks added: 0).

## Coverage (user 2026-11-30: as fast as possible, close to 100 %, the suite evolves with every change)
- Measured, not estimated: `tests/qa/coverage/inventory.py` extracts the product surface from the code: web topics (admind `topic()`), web ops (`"x.y" =>` in api.rs), C daemon socket commands (`strcmp(line,"CMD"` in `package/nuubos/*/src/*d.c`), init scripts of enabled packages, libretro cores (expect/cores.txt), systems (systems.conf). 731 items on 2026-11-30.
- A test claims items with `# covers:` (globs allowed); a package host test counts for the daemon commands it sends; `coverage/extra.map` for the rest. Existence is not coverage: a core counts only when a test launches it, an op only when a test calls it and checks its effect.
- COV-1 (nightly, host): fails on a new uncovered item and on stale lines in `coverage/debt.txt` (the accepted gap, may only shrink). Baseline 2026-11-30: 165/731 = 22 % (services 100 %, web topics 66 %, daemon commands 27 %, web ops 0 %, systems 3 %, cores 0 %).
- Not yet in the inventory (to add): CLI subcommands, Settings rows (string ids per page), Rust daemons' commands (admind ops are covered through the web), Quick Menu rows, OOB steps.
- Speed rules: one SSH master per run; one remote script per test instead of many calls; host tests in parallel (`xargs -P nproc`: HOST-1 110 s -> 61 s, bounded by files.sh); polling with a deadline, never fixed sleeps (screens: `ui_shot_until NAME SECONDS CHECK...` retakes a capture until the check passes); devices run in parallel (one runner per device); expensive work (OTA, soak, every core) only at rc/stable.

## Host harnesses (2026-11-30)
- **Daemon sandbox** `tests/qa/lib/sandbox.py`: a C daemon, unmodified, compiled on the host with gcc from its sources and `-l` flags as listed in the package `.mk` (cached in `.cache/nuubos/qa-daemons`), run in bubblewrap: own user/pid/net/ipc namespaces (`--unshare-all`, no network), root uid inside with CAP_SYS_ADMIN/CHOWN/FOWNER/DAC_OVERRIDE valid only in the namespace (usersd bind-mounts), `/run /state /userdata /media /tmp /var` = folders of a temporary root, `/usr` and `/etc` = host entries bound one by one (an overlay cannot take new mount points) with `/usr/share/nuubos` and `/etc/nuubos` from `output/h700/target`, empty `/dev/input`, a private dbus-daemon as system bus for daemons including `dbus.h`. `fakes={console path: script}` replaces a whole directory (e.g. `/etc/init.d/S05nuubos-storage`, calls logged), so never fake into `/usr/bin` or `/sbin` (a symlink there). `restart()` keeps the folders (persistence tests). Nothing reaches the host's systemd, D-Bus, network or files.
- **DAEMONS-1** (`host/daemons.py`): every inventory command of every daemon, bare and with 5 junk argument sets: answered within 4 s, daemon alive. 17 daemons run in the sandbox; lightingd (no socket of its own), rgbd (exits without RGB hardware), wifid (needs wlan0) are console-only. First run: no crash, no hang.
- `# games: gbc psx` in a test that needs `fixtures` (2026-12-28; user: no useless writes on the card): only the test games of those systems are copied, for all the selected tests together; without the line all of them (~70 MB a run). Group device tests in one run; what fills or rewrites files goes on a tmpfs, as in EMU-20.
- `QA_SANITIZE=1` (2026-12-28): the sandboxed daemons are built with AddressSanitizer and UBSan (own cache `.cache/nuubos/qa-daemons-san`), findings in `.cache/nuubos/sanitize` or `QA_SANITIZE_LOG`. D-HOST and DAEMONS-1 were clean, and so were 1.6 million broken messages to 17 daemons. Worth a run after changes to a daemon's parsing.
- **Functional per daemon** `host/d_<daemon>.py` (run in parallel by D-HOST, `# covers:` line in the file): d_usersd (28 checks), d_streamd (51), d_systemd (41: every SET validated + persisted across a restart, RESET SYSTEM SETTINGS restores the defaults and attempts the 5 other owners; never run on the console). mediad without a profile and a player only shows its guards (no-session): playback = MED-1 with the real player.
- **WEB-OPS** (`host/web_ops.py`): the real nuubos-admind (host build: `cargo build --offline --release --target-dir /workspace/.cache/nuubos/qa-host-target` in `package/nuubos/nuubos-remote/src`, inside nuubos-dev:0.5 with `CARGO_HOME=/workspace/dl/br-cargo-home PATH=/workspace/output/h700/host/bin:/usr/bin:/bin`, ~60 s) with fake daemon sockets, fake tools in `$NUUBOS_ROOT/usr/bin` and a private D-Bus whose fake services answer any method. Every action of `api.rs action()` is parsed from the source: arguments from its validators, the expected backend (socket + literal command prefix, tool, job, D-Bus method) from its arm; valid call = HTTP 200 + exactly that backend; first one_of/int/flag argument set to a bad value = 409 + no backend call (`unwrap_or` fallbacks excluded). Every socket/tool/file topic: 200 + JSON + the backend. 146 actions + 37 topics in 7 s; the 7 D-Bus topics must be in WEB-2's covers (checked). Needed a test hook: `svc::bin()` prefixes `NUUBOS_ROOT` (empty on the console: same paths), 2026-11-30.
- Inventory rules learnt: daemon commands = literals compared with the received line (`line|command|cmd|verb|op|l`), not followed by `=` (config-file keys) and not ending in `_` (prefix matches); `coverage/not-items.txt` = reviewed exceptions (RetroArch/RetroAchievements replies). 2026-11-30 (evening): 625 items, 66 % functional (web 100 %, services 100 %, daemon commands 62 % functional / 97 % robust, systems 19 %, cores 26 %); earlier the same day: 605 items, 58 % functional (web 100 %, services 100 %, daemon commands 54 %, systems 3 %, cores 0 %), daemon commands robust 96 %.

## Test games (user 2026-11-30: free games, heavy enough to test, never in the image)
- `tests/qa/fixtures/roms.tsv` (system, file, URL, pinned sha256, source, why) + `fetch.sh` -> `.cache/nuubos/qa-roms/<system>/` (gitignored; never in the repo or the image). Sources and terms: RetroBrews (retrobrews.github.io: free, each game approved by its owner, not for sale; licence txt per game in its repo), mamedev.org free ROMs (downloaded from mamedev.org itself, non-commercial: nothing is redistributed), GitHub releases under MIT (Saymond/PSP-apps Cornell Box ray tracer = heavy PSP VFPU load, 7.9 fps on the RG40XX-V; kkzero241/bunnygarden NDS 3D). Not usable: projects without a licence (Counter-Strike DS), itch.io-only downloads (240p Test Suite: GPL, sources for N64/Saturn/NeoGeo/PCE/X68000/Dreamcast: build it ourselves), PDRoms (no site-wide terms: game-by-game check only).
- Runner resource `needs: fixtures` (`lib/fixtures.sh`): copied once per run to `roms/<system>/qa-fixtures/`, scanned, removed at the end with `libraryctl delete` (file + catalog entry), then `rm -rf` of the folders and a rescan; the sorted catalog must be identical to before (checked; on the RG40XX-V the md5 too). 2026-11-30 first run: 17 test games, all at full speed but the PSP ray tracer, catalog identical.
- BIOS: many systems need a copyrighted BIOS that the tests cannot ship; `qa_bios_missing SYSTEM` (biosctl `missing`) makes EMU-2/EMU-4 skip them with the reason. Full system coverage needs a test console with the maintainer's own BIOS files.
- Coverage rule (COV-1): a system with a test game in roms.tsv or a self-built ROM (fixtures/src Makefile) is covered by EMU-4; the cores cores.conf lists for it are covered by EMU-2 (which tries every bundled core of the system). Not counted (2026-11-30 correction, they had been): games marked "needs the ... BIOS" in roms.tsv (c64, coleco: always skipped on the RG40XX-V) and Amiga (no Kickstart: the core starts, our disk does not run); they count once a BIOS-equipped run is tracked.
- Third round (2026-11-30, evening): 22 more downloads, explicit licence each (roms.tsv `source` column): N64brew Game Jam 2024 (MIT, 12 MB, both N64 cores), richstokes/dreamcast-homebrew gravity-wave.cdi (MIT; rolling `continuous` release: re-pin when it changes), VUEngine Platformer Demo (MIT), Stargunner NGPC (MIT), Kaiju Siege PCE (MIT), Westen House MSX (Apache-2.0), HexGL 32X (MIT), klukji Tetris XEX for atari800 + atarixe (MIT), Deathtrap Pokémon Mini (gameblabla licence: redistribution allowed), Moon Knight Vectrex (GPL-3.0), TIC-80 bunnymark (official repo, MIT), Lutro IYFCT (GPLv3 + CC BY 3.0), Portal Golf PICO-8 (BBS tag CC4-BY-NC-SA; Celeste is "No License" there: not used), Defender Atari ST (BSD-2), Waternet Game Gear + Mega Duck (MIT), Timmy Time Adventure DOS (GPL-3.0), Lure of the Temptress ScummVM (freeware from scummvm.org), the PS1 240p Test Suite (GPL-2.0) + `QA Two Discs.m3u` (the same disc twice: EMU-6 multi-disc), alienar.zip also as `fbneo`. `fetch.sh` 7th column: `member:` (one file of a zip), `unzip:` (a folder), `repack` (GitHub archive -> .lutro), `text:` (.scummvm id, .m3u). Rejected: no licence file (WonderCell, Super Uwol SG-1000, Celeste 2), itch.io-only (Backrooms 32X, 240p Neo Geo/PCE builds).
- Self-built test ROMs (`tests/qa/fixtures/src`, our own code, `build.sh` in the `nuubos-qa-fixtures:2` container: cc65/ca65, SDCC sdasz80, NASM, Python image writers in `mkrom.py`, OpenJDK (J2ME MIDlet); rebuilt when a source is newer than a ROM): Lynx (cc65 TGI), Supervision (cc65), Atari 7800 (ca65; MARIA needs DMA on with an empty display list or the screen stays black), WonderSwan (NASM, 128 KB, header + checksum), SG-1000 and Amstrad CPC (.sna v1) and SAM Coupé (boot sector at track 4 + "BOOT", palette via CLUT port 0xF8) in Z80, PC Engine CD (HuC6280 code in the IPL sector: the 2 boot sectors are HuC's `ipl-scd.dat`, pce-devel/huc Boost licence, fetched pinned by build.sh), Amiga (boot block + empty OFS volume). Each one changes the whole picture every frame: EMU-4 takes 3 captures 0.7 s apart and needs > 10 % of the screen's centre to change (notifications and the overlay strip excluded; a blinking "PUSH RUN BUTTON" stays below). That check caught three false passes while writing it (7800 black screen with only the overlay changing, Amiga, PCE-CD "LOAD ERROR").
- PC Engine CD: the System Card waits for RUN, pressed by `tests/qa/device/evdev-press` (pushed like the other tools): it writes EV_KEY into the built-in controller's evdev node (`gpio-keys-gamepad` on the RG40XX-V, `QA_PAD_NAME` otherwise), which inputd reads as a real player-1 press; the uinput bench pad is player 2 and shows a connect/disconnect notification.
- Left on the RG40XX-V: Neo Geo (own cart with ngdevkit's header + security code and a nullsound-like Z80 stays on the MVS crosshatch; FBNeo checks every ROM CRC, so `neogeo` needs a real set such as the 240p suite's), Sharp X1 (boot disk not written), CPS1/2/3 (no free content: approved exception), and the 33 systems without their BIOS on that console.
- Limit: emud's fps counts frames, so a core showing an error screen (FBNeo "romset is missing files") passes the fps check of a downloaded game; the picture check covers the self-built ROMs only.
- `QA_FIXTURE_SYSTEMS="sys ..."` limits EMU-4 to those systems (while working on them).

## RC6 run on the RG40XX-V (2026-11-30)
- OTA RC4 -> RC5 (GitHub, 73 s) -> RC6 (SourceForge ~90 min: master.dl only), slot A confirmed. nightly + rc device levels green: BOOT, KER-2 (high speed SDIO), NET-1/2, SSH, SMB, BT, WEB-1/2, OTA-1, STO-1, EMU-1..4 (12 cores with the console's games, 17 test games). Eli's profile active again after every run, QA profile and test games gone, catalog md5 unchanged.
- Harness lessons: `remote` (ssh) eats the stdin of a `while read` loop (read from fd 3); the SSH ControlPath must be short (`$XDG_RUNTIME_DIR/nuubos-qa-%C`); emud measures fps only with the performance overlay on (turned on in the QA profile only, `qa_emu_overlay_on` checks the active profile first); the console has no `timeout`, `nc`, `curl`, `date +%N`.
- Sandbox lessons: `/etc` is a writable copy (regionald replaces /etc/localtime and /etc/timezone; a bound host file there gives EBUSY); folders with more than 200 entries on the way to a fake become a tmp overlay (bwrap allows 9000 arguments); fakes can live anywhere, e.g. `/usr/lib/nuubos/nuubos-tailscale-get`.
- Findings: (1) WEB-2 audio topic timed out once ~40 s after boot (WEB-3 on the CubeXX); (2) tsd answers `ERR unknown` to CANCEL without a running install (the UI only offers it during one; a clearer reason for 1.1); (3) SourceForge serves everything from master.dl at ~80 KB/s.

## Building on macOS (Thiago, 2026-11-30)
`docker/development/Dockerfile` is multi-arch (linux/arm64 native on Apple Silicon) and has a `builder` user (uid 1000); `scripts/dev-mac.sh` keeps output/, dl/, .cache/ and the home in Docker volumes (case-sensitive, fast) and `--export` copies the images out; docs/technical/building.md "Building on macOS". Built and checked on linux/amd64 only (tag removed after the check); arm64 first run = Thiago.

## Second round (2026-11-30, afternoon)
- Console tests added (RG40XX-V, RC6, all green): WEB-3 (restart, every web topic right after boot: the morning's audio 503 did not come back), PWR-1 (3 product Sleep + RTC wake cycles via /sys/class/rtc/rtc1/wakealarm; HyperSleep off for the test and back; poll for "unreachable", entering sleep takes >8 s), AUD-1 (every audio setting written back unchanged, volume key, short sounds, lifecycle park/resume), AUD-2 (reset-defaults, then every value back; the reset writes the AUDIO_SYSTEM_*_ENABLED lines that were implicit), REG-1/REG-2 (time zone/keyboard written back, manual time = now then automatic + sync), TERM-1, RGB-1 (the user's effect re-applied through lightingd after; an animated effect re-activates rgbd at once after OFF), PORT-1 (real PortMaster download+install, a test port: sandbox hides /userdata and /state, mount helper bind/umount/squashfs, pause/resume/quit, launch as a library game, PortMaster's interface; then removed; a scanned port stays in the catalog as unavailable when its file goes: delete it with libraryctl AFTER the rescan), EMU-5 (NDS layout/corner via raw commands, hotkey, advanced menu, overlay text, card lost for SD1 and SD2 games, RetroArch reset in the QA profile; `emuctl menu` is the menu WITHOUT a game), TS-1 (stable: real Tailscale install, sign-in link, logout, remove).
- Host daemon tests added: d_mediad (fake mpv speaking mpv's JSON IPC, `lib/fake_mpv.py`: each command checked in mediad's state and in the mpv command), d_libraryd, d_portsd, d_inputd (pads released when the owner connection closes), d_castd (fake session + OpenH264 downloader), plus the earlier ones: 13 daemons, ~420 checks.
- `tests/qa/device/qa-sock.c`: one raw line to a service socket (the console has no nc); built by `tests/qa/device/build.sh` with the Buildroot cross gcc in the container into `.cache/nuubos/qa-sock`; the runner copies it to /tmp for the run and removes it.
- Sandbox: fakes are bound file by file (a fake folder replaced all of /usr/bin once: exit 127).
- Restores must be idempotent (`... && {...}; true`): they also run after a test that already cleaned up.
- Inventory noise removed (reviewed in coverage/not-items.txt): config/app-file keys (jobd, libraryd, emud achievements), lines a daemon receives from others (portsd HOTKEY, lightingd POST/UPDATE/DISMISS, emud NETPLAY/SET_CORE_OPTION), an rgbctl message word; ctl literals count only when the ctl opens that daemon's socket (jellyfinctl talks to Jellyfin).
- Status: 492/604 = 81 %: web 100 %, services 100 %, daemon commands 240/241 (DISC needs a multi-disc test game), systems 17/85, cores 15/57. What is left is test games: ~33 systems runnable on the RG40XX-V without a missing BIOS, ~30 need a BIOS it does not have, CPS1/2/3 have no free content at all (only commercial boards).
- Console leftover to clean by hand: `/userdata/roms/ports/.nuubos/home/.config/retroarch/retroarch.cfg` (26 bytes, `video_fullscreen = "true"`, created by the first PORT-1 run; my rm was blocked by the safety classifier). PORT-1 now removes the session home it creates.

## UI (user 2026-11-30: "all of the UI must be tested")
- Host, UI-H (nightly; every language at stable): `tools/ui-shot` renders 253 scenes x 5 resolutions (1265 PNG, 26 s) and compares their sha256 with `tests/qa/expect/ui-shot/<lang>.sha256`; changed or vanished scenes fail, new ones are listed. Look at `output/ui-shot/<lang>/<scene>_<WxH>.png` against `.cache/nuubos/ui-golden/<lang>/` (local references, 65 MB per language), then `tests/qa/ui/approve.sh <lang>`. Mock clock: each snapshot starts on a 780 s boundary (divisible by every endless animation's period: 60 s and the 1.3 s launch bar); with 60 s a new scene used to shift `launch` / `launch_sync_wait` / `qm_game_closing`. An endless animation with a new period must divide `BOUNDARY_MS` (main.rs) too.
- ui-shot made deterministic and fast (2026-11-30): a mock clock (`Platform::duration_since_start`, advanced by `shot()`) replaces the real 220 ms sleep per image (5 min -> 25 s), and each snapshot starts on a 60 s boundary of it so endless animations (progress bars, spinners, caret) land on the same frame. Scenes build on the state the previous ones left: UI-H always renders the whole list in order (one scene alone can differ).
- 13 views had no scene and got one (Wi-Fi saved networks 3 and network detail 4, Bluetooth devices 7 / known 8 / pairing 9, Player Assignment 11, Controllers 12 and detail 13, System Information 21, profile avatar 26, BIOS Files empty 53, Collections 71); shared models added for them (saved networks, Bluetooth devices, controllers, player assignments), which changed connectivity/controllers/rumble/cast scenes (reviewed, approved).
- Inventory `ui.view:<id>`: views in home.slint (`settings-view == N`) + Home's Rust (calls, constants); covered when ui-shot sets it. View 70 (old Find a Game page) is dead: no code opens it (Find is the Home overlay): not-items, remove in 1.1. Static analysis cannot prove the others reachable (Home computes some view numbers): the console layer does.
- Every test script ends with `qa_done` (exit = QA_FAILED): without it a `check` FAIL still reported PASS (found 2026-12-22 writing UI-11; UI-9 had the same gap, fixed).
- Console tools `uinput-nav` and `drm-grab` are cross-built by `tests/qa/device/build.sh` and copied to /tmp for a run. Tests with `level: manual` (e.g. EMU-94, melonDS PGO training) never run in a level run, only with `--only`. The runner reruns build.sh first when a cached tool is older than its source (2026-12-18: a stale uinput-nav ignored the new `P` chord and UI-10 failed). `lib/ui.sh`: ONE persistent pad (`/tmp/uinput-nav @` fed through a FIFO, kept open by a `sleep`; kill with `pkill -f "uinput-nav [@]"`, `"sleep 10000[0]"`: the plain pattern matches the killing shell itself), `ui_shot` (PPM of the scanout to the host), `ui_shot_check` (not blank; differs from the previous screen), `ui_ctx` (/run/nuubos/ui-context). Captures hold personal data (profile, network names): they stay in output/qa.
- UI-1 (Start opens Settings, every rail category and its page, back to Home, nuubui-home pid unchanged), UI-2 (Quick Menu: Menu key -> inputd `menu_open=1`, Down/Up, B and Menu close; NEVER A/Left/Right there: the focused row can be a volume/brightness slider, Sleep or Power Off), UI-3 (Home in the QA profile: rows, cards, system grid, A = Play starts the game in the QA profile, quit). All green on the RG40XX-V RC6; nightly console level 13 tests in 2 min 18 s.
- Finding: the first game in a new profile shows RetroArch's OSD "Saved config to /userdata/users/<id>/appdata/retroarch/retroarch.cfg" (a technical path in front of the user): 1.1.
- Next: every row of every Settings page on the console (Down only, captures), Quick Menu in a game (QA profile), Game Details and start sheet actions, on-screen keyboard, text-overflow check on the ui-shot images (all languages), OOB on a dev console (needs a fresh setup), uinput-nav for the remaining inputs (hotkeys, volume keys with restore).

## Findings from the test games (2026-11-30, open-items.md item 7)
- FIXED 2026-11-30 (emulation.md "Platform by the BIOS present"): Amiga without a Kickstart started to a dark screen ("Kickstart ROM not found") although bios.conf says optional; Geolith with only neogeo.zip did not start (core default AES needs aes.zip). emud now picks, for the session, the Amiga model whose Kickstart is present (else AROS) and the Neo Geo system whose BIOS is present. AROS does not run our test boot block (light grey screen), so EMU-4 still checks the Amiga picture only with a Kickstart.
- Lutro: the core creates only the folders a .lutro zip lists, so a zip without folder entries fails without a message (our first repack). Upstream behaviour, 1.1 at most.
- PORT-1: removing PortMaster recreates `<ports>/.nuubos/home` (empty); its restore now removes it when the user had none.
- Runner: a console on the charger may start down to 10 % (30 % on battery).

## Coverage at the end of 2026-11-30
596/655 = 91.0 % (CPS1/2/3 approved exceptions in `coverage/not-items.txt`, user 2026-11-30): web 100 %, services 100 %, daemon commands 241/241, ui.view 54/54, systems 43/82, cores 37/57. BIOS-dependent systems: after the user collects the BIOS files. Last device run (RG40XX-V, RC6): EMU-4 (51 test games: 2 BIOS skips, Amiga picture check skipped), EMU-6, PORT-1 green, console identical afterwards.

## Catalogue
Level: N = nightly, R = rc, S = stable. Status todo unless noted.

### Build and image (I)
| ID | Level | Check |
|---|---|---|
| IMG-1 | N | version, build id and default update channel match the level being released |
| IMG-2 | N | rootfs: every nuubOS daemon, init script and CLI present and executable; expected libretro cores list (diff against a committed list) |
| IMG-3 | N | final rootfs (`rootfs.tar`): our overrides of upstream files survive a reinstall of that package (BlueZ `main.conf`, no `/etc/ssh`, no `S50lighttpd`), kernel interface names kept (`80-net-name-slot.rules` override), every NEEDED library of the target ELFs present |
| IMG-4 | N | Device trees: each panel gets the reset level and the supply its driver asks for (GitHub #50) |
| KER-1 | N | kernel config guards: KFENCE off, debug options off, required drivers built (list committed) |
| KER-2 | N | kernel patches/DT: SDIO speed mode and other "known dangerous" settings match the committed expectation |
| KER-3 | N | A 32-bit program with CP15 barriers runs, on the processor itself (`abi.cp15_barrier` = 2) |
| L10N-1 | N | every string id used by UI/web/daemons exists in the catalog; no language missing ids (or the gap is listed and accepted) |
| IMG-3 | R | sizes: image, payload, legal-info under budget (budget committed, a jump = fail) |
| IMG-4 | R | release artefacts: manifest format, signature verifies with the public key, payload sha256 / image sha256 match |
| LIC-1 | S | legal-info: every package has license texts; sources present (or in the shared `sources/`) where the license needs them |

### Host (H)
| ID | Level | Check |
|---|---|---|
| HOST-1 | N | all package tests (`package/nuubos/*/tests/*`) in Docker, one command, a summary per test |
| HOST-2 | N | `cargo test` of Home, Quick Menu and admind for the PC (image `tests/qa/host/rust`, build kept in `.cache/nuubos/rust-tests`: first run ~8 min, then under a minute); an empty library stands in for the ARM compositor (`NUUBOS_SCREEN_LIB`) |
| HOST-3 | R | `tools/ui-shot` at 640x480, 720x720, 720x480, 1280x720, 1080p in en: pixel diff against approved goldens (a change needs approval) |
| HOST-4 | S | ui-shot in every language: no text overflow/clipping (detector on the label boxes) |
| WEB-H | N | web panel against an empty fake admind (`tests/qa/lib/fake_web.py`, headless Chromium: `QA_CHROME`, PATH or Playwright's headless shell): every page route loads with no uncaught JS error and the rail lists every `page()`; added 2026-12-04 after RC6 shipped a `pages.js` SyntaxError the API tests could not see; what a failed Wi-Fi/Bluetooth operation says has no English reason |

### Boot and base system (D)
| ID | Level | Check |
|---|---|---|
| BOOT-1 | N | clean boot: Home reached within the budget, no unclean-start record, Home up at the first try (with a TV too), every service running (`S*` list per device profile) |
| BOOT-2 | N | dmesg after boot: no oops/WARN/BUG, no panfrost faults, no iommu page faults, no new error lines vs. the device's baseline |
| BOOT-3 | N | slot status: running slot confirmed, `result=ok` |
| BOOT-5 | N | STATE checked by e2fsck before the mount (`/run/nuubos/state-fsck` rc 0/1), no "mounting fs with errors" |
| BOOT-4 | S | reboot loop x10: each boot clean, boot time stable |
| STO-1 | R | SD1 and SD2 state, free space, rw test file inside a QA folder (deleted), exFAT and ext4 |
| DIAG-1 | R | Diagnostics report: created, contains the expected logs, redaction (no credentials, no Wi-Fi keys) |
| REC-1 | S | Safe Mode entry/exit (manual parts listed) |

### Network and services (D)
| ID | Level | Check |
|---|---|---|
| NET-1 | N | Wi-Fi associated, IP, DNS, HTTPS fetch to SourceForge and GitHub |
| NET-2 | R | throughput LAN (host <-> console) both ways, no rtw88/SDIO errors in dmesg during it |
| NET-3 | S | Wi-Fi soak (`tools/wifi-soak.sh`) 30 min + reconnect after an AP drop (manual) |
| NET-4 | N | USB radios without one: every dongle driver loads (firmware not tried); the built-in radio taken away and put back: wifid ends and starts wpa_supplicant, the top bar follows, connected again (Reddit, 2026-12-29) |
| NET-5 | N | direct network (netplay without a router): opened, closed, and left by a wifid that is killed; the home Wi-Fi, the top bar, the packet filter and the address service are as before each time |
| WEB-1 | N | web admin: enable (state saved), 80 -> 308, 443 TLS answers, certificate valid, sign-in with the device credential, restore state |
| WEB-2 | N | web API: GET every topic, SSE stream sends a first snapshot, static assets load (status 200, CSP header) |
| WEB-4 | N | Theme Studio round trip on the console: duplicate a colour theme, upload a picture, save, version saved/restored/removed, export holds the picture, delete, import again; the user's theme selected again |
| WEB-3 | R | web actions that are safe to toggle and restore (a setting round trip), session ends after Regenerate is NOT tested (changes the user's password) |
| WEB-4 | R | web from a second LAN host (not only from the console itself) |
| SSH-1 | N | SSH with the credential (implicit), SFTP lands in /userdata |
| SMB-1 | R | SMB enable, `smbclient -L` and a read, restore state |
| BT-1 | R | bluetoothd up, adapter powered, a scan sees something (or SKIP) |
| SYNC-1 | R | Syncthing daemon status and the sync state of a game, read-only (no changes) |

### Updates (D)
| ID | Level | Check |
|---|---|---|
| OTA-1 | N | `nuubos-updatectl check` on every channel answers (no `ERR`), from SourceForge and from the GitHub fallback |
| OTA-2 | R | download speed of the payload from the real backend over budget (> 1 MB/s) |
| OTA-3 | R | full OTA from the previous release to the candidate (download job, install job, reboot, confirm, version) on every Tested device; then back to the user's state is not needed (newer is fine) |
| OTA-4 | S | rollback: a slot that does not confirm returns to the old one with STATE restored |
| OTA-5 | S | low battery refuses the install; pre-update backup to SD2 restorable |
Open design point: an OTA test BEFORE publishing needs the candidate on a source the console trusts. Plan: a LAN mirror with the candidate manifest signed by the release key (the key is only on the maintainer PC) and a test-only source override on the console (code change, 1.1).

### Emulation (D, QA profile)
| ID | Level | Check |
|---|---|---|
| EMU-1 | N | one game per smoke system from the console's catalog, CRT look on, what the console had learnt about the game forgotten first: running, full speed (50 or 60) in 5 seconds of 6 with the CPU limit on, no need of the full clock, quit clean |
| EMU-2 | R | every bundled core runs a real game (per-game core override), running core = the one asked |
| EMU-3 | R | pause/resume, slots, save/load state, fast forward, reset, screenshot, states list |
| EMU-4 | R | every test game (downloads + self-built ROMs) runs; self-built ones: the picture changes; catalog identical after |
| EMU-5 | R | NDS layout/corner, hotkeys, RetroArch menus, overlay text, RetroArch reset, games card lost |
| EMU-6 | R | multi-disc: two discs listed, DISC changes disc through the tray, game still running, bad index refused |
| EMU-7 | R | PSP GPU readback modes (1.1, PR #55): the PSP test game runs with `ppsspp_skip_gpu_readbacks` disabled, enabled and texture; the option keeps its value |
| EMU-8 | N | Preemptive Frames saved as on: the game plane is the panel's size, not larger (RetroArch patch 0017), snes9x and Beetle Supafaust when installed; QA profile |
| EMU-10 | N | Nintendo 3DS through Pocket Native (2026-12-22): manifest/launcher/system in the image; with a game the user built (never shipped): emud picks Pocket Native, Video Driver Auto = OpenGL ES, launch = portsd emulator session, env (commit-first, NUUBOS_VIDEO, saves in the profile, shared caches in /cache (zakuro + mesa_shader_cache) filled), settings.toml renderer + 60 fps default marker, OpenGL ES in the log, quit clean; QA profile |
| EMU-11 | N | PSP buttons: the pad probe (`tools/latency/psp-probe`, built by `fixtures/src/build.sh` in PSPSDK's container) in PPSSPP standalone sees every button, from a profile with nightly 4's wrong L/R map |
| EMU-12 | R | Buttons of every system: RetroArch's button descriptors of every core with a game or BIOS on the console against the approved table (`expect/pad-map.txt`, 57 cores 2026-12-25), and the names of the Controls page against them (N64 was wrong) |
| EMU-13 | N | PSP sound and 30 fps: the beat probe (`tools/latency/psp-beat`: 30 pictures a second and a hum) is heard at 6 starts of 6, one after a crash (kill -9); 95 % of its pictures stay exactly two refreshes |
| EMU-14 | N | Dreamcast: Tokyo Xtreme Racer 2's replay goes on moving (at least 40 different pictures in 2 s, three times); skipped without the game |
| EMU-15 | N | Dreamcast standalone: every button of the console reaches the game, a state saves and loads while it runs, its picture, quit |
| EMU-18 | N | Every bundled core loads, starts and takes or refuses a file that is no game, without BIOS (`tests/qa/device/core-probe.c`, three at a time): crashes, hangs and missing symbols after an update of the ~20 cores no test game can reach. The probe answers options with their defaults (cap32 crashes without). Not coverage: a core counts only when it plays. vice_x128 waits for ever without its ROMs; emud asks for them first |
| EMU-19 | N | Amiga, C64, Saturn, Mega-CD: a game of the console runs at a speed and its picture changes (QA profile); a system without BIOS or game is named in the log |
| EMU-24 | N | PICO-8 Splore: the Controls of the PICO-8 System Settings reach the user's own PICO-8 (a stand-in on a tmpfs over `bios/pico-8`, the console's real button) (Discord, 2026-12-29) |
| EMU-25 | N | Automatic Save off for a game and for a system: a plain start is from the beginning, quitting leaves the save states as they were |
| EMU-26 | N | The user's own bezel and a muOS `.frag` shader seen on the screen (colours of a screen capture) with Vulkan and OpenGL; the bezel in the standalone PSP emulator |
| EMU-27 | N | A save state names its emulator: shown with its name, left alone by Resume, opens with the emulator that made it; the automatic ones do not overwrite each other (two real Game Boy cores) |
| (planned) | S | 1 h soak per heavy core (PSP, N64, NDS, DC): no crash, temperature and fps logged |

### UI on the device (U)
| ID | Level | Check |
|---|---|---|
| UI-1 | N | Home reachable, Settings opens, every top-level Settings page opens by uinput navigation and the UI stays alive (pid unchanged) |
| UI-2 | R | captures of the main screens compared to the ui-shot goldens of that resolution |
| UI-3 | S | every Settings page and Quick Menu page on every resolution, manual visual pass |
| UI-13 | N | Settings with the buttons (QA profile): Syncthing off and on again without the setup guide, the Beacon game opens, plays and closes |
| UI-14 | N | One keyboard (QA profile): X, Y, L2/R2, Start and B do the same in Find a Game, the profile name and Game Details > Rename |
| UI-15 | N | Files: L1/R1 move a screen of rows, stop at the ends, position chip (QA profile, nothing opened or changed) |
| UI-16 | N | Netplay: a game joined (a stand-in host on the console, `netplay-host`) opens with its cover, also one that is not on Home (user, 2026-12-29) |
| UI-17 | N | Find a Game: a result opens with its cover, also one that is not on Home (user, 2026-12-31) |
| UI-18 | N | Game Details shows a new cover when it comes, with the page open (user, 2027-01-01) |

### Power and hardware (D + M)
| ID | Level | Check |
|---|---|---|
| PWR-1 | R | sleep/wake x3 (rtc wake), services and Wi-Fi back, no dmesg errors |
| BOOT-9 | N | Continue Last Game at Start: the game a Power Off closed opens by itself, a button on Home keeps Home, nothing after a restart |
| PWR-6 | N | Hold Power to Turn On: each value in the AXP717 (REG 26 bits 1:0), the other key times untouched, kept in the settings |
| PWR-7 | N | The seconds before the services are up: Restart from the Quick Menu waits and is not lost, the closing picture in the profile's language (user, 2026-12-26) |
| PWR-8 | N | A GBA game that needs the full clock all the time (`cpu_step=3`): held while played, free when paused, with the screen off and at Home (user, 2026-12-26) |
| PWR-9 | N | The HDMI controller is set up again after a sleep (its registers are spoilt first, no TV needed): red picture and unplugged TV unseen, kernel patch 0129 (user, 2026-12-26); the scalers get their coefficients back (red menu, 0133) and the sound goes on (0134), with a TV (2026-12-27) |
| PWR-10 | N | The console sleeps by itself after the set time, also with a pad whose stick flickers at rest (GitHub #73) |
| PWR-11 | N | The charging screen's percentage (`nuubos-charge --level` on a copy of the supply's values) is Home's, not the gauge's (Discord, 2026-12-27) |
| PWR-12 | N | After a sleep without the lifecycle hooks the speaker is still parked (kernel 0140), the light is on (0139), the power LED lit (0204), and the codec runs when the amplifier comes back (user, 2026-12-29); HyperSleep itself needs the power button |
| PWR-2 | S | sleep/wake x20, HyperSleep, overnight drain (super standby baseline) |
| AUD-4 | N | volume key held then released: the volume stops with it (0.25 s) |
| SRC-1 | N | host: fixes that need a commercial game or a BIOS to see are still in the sources, for the renderer in use too (Flycast overlays, Mesa streamed textures, Saturn BIOS, NES borders) |
| MEM-1 | N | no 2 MB pages in the services, services at most 36 MB, library scan within 1 s + 1 ms a game of CPU |
| MEM-2 | N | beside a GBA game: Home and services within their memory, CPU of all that is not the game |
| HW-1 | R | `tests/platform` quick on the device (display, audio, input, storage, power) |
| HW-2 | S | `tests/platform` full |
| MAN-1 | R | manual: buttons, sticks, volume/brightness keys, headphones, one game played 2 min |
| MAN-2 | S | manual: lid (clamshells), rumble, RGB, HDMI plug/unplug, BT controller, USB-C audio, fresh flash + first setup, every resolution |

### Other areas
| ID | Level | Check |
|---|---|---|
| PORT-1 | R | portsd sandbox starts a harmless fixture port (shipped by the runner in a QA folder, removed after) |
| PORT-2 | R | 32-bit ports: ERR armhf without the runtime, real runtime download (SourceForge), a 32-bit test program loads SDL2/EGL/GLES from it, unmounted after, removed (a user's runtime set aside and put back) |
| PORT-3 | R | every port on the console, KOReader and the external applications: starts, draws a picture of its own (not Home's, not one colour), takes the D-pad, quits, Home is back |
| PORT-5 | N | desktop OpenGL ports in 64 and 32 bit (`qa-gl`: shaders linked before the first draw, glBegin alone): right picture, 60 fps, no GPU fault; a port folder with thousands of files answers in time |
| SCR-1 | N | scraper host test incl. failing sources (exists: `scraper.py`) |
| MED-1 | S | media player: play a fixture video and audio file |
| STR-1 | S | Moonlight/Steam Link/cast: daemons present; manual session on the maintainer's setup |
- EMU-95 (nightly, 2026-12-18): a GPU-heavy user core preset (synthetic, `EMU-95.glsl`) on the Game Boy: GPU fragment busy >= 88 % and >= 47 fps, i.e. labwc's late commit does not lose frames when the GPU work runs past the deadline (input.md "Late commit and GPU-heavy frames"). The synthetic shader averages its taps: the picture is blurred on purpose while it runs.
- Battery guard (run.sh, 2026-12-18): 30 % on battery / 10 % charging, on the percentage the console shows (statusd `battery.percent`, the per-model curve); the gauge's `capacity` is the fallback and is logged as `battery_gauge` in device.txt (it reads ~20 points low on the CubeXX).

- Taking the TV away by software (2026-12-27): `echo off > /sys/class/drm/card0-HDMI-A-1/status; echo change > /sys/class/drm/card0/uevent`, back with `echo on`, then `echo detect` and the uevent. Never `off` then `detect` alone: dw-hdmi keeps its own copy of the force (`dw_hdmi_connector_force()`, not called by `detect`), so its PHY stays off: Home, DRM and the mixer all say the TV is on, both screens are dark. After `on` it no longer watches the receiver sense: restart the console before a hand test. Quick look: `picture=` of PWR-9 (PHY lock 0x6003004 bit 0).
- 2026-12-29: EMU-2 reads the game's `cpu_step` before the launch (the game could learn the full clock during the run and the check then wanted three images). The fake Syncthing of `sync.py` writes its state whole (it was read half written on a busy PC). `charge-level.sh` holds the mean battery curve's value: it changes with every new model's curve. EMU-22, EMU-23: programs of birdOS in `tests/qa/device/gl-*.c`, `core-tilt.c`.
