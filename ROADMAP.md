# nuubOS roadmap

Where nuubOS is going: the known bugs of the current release and the features planned
for the next ones. There are no dates: a version is released when it is ready.

How it works:

- `main` is the stable release. Bug fixes go into the version in development: first in
  its nightlies, then in the next stable (no separate hotfix releases).
- Every new version is developed in its own branch, named after its codename
  (1.1 "Beacon" = `beacon`), and merged into `main` when it is released.
- Codenames go in alphabetical order: Atlas (1.0), Beacon (1.1), Compass, Driftwood,
  Ember…
- Requests and reports: [GitHub issues](https://github.com/nuubos/nuubOS/issues) or the
  [Discord](https://discord.gg/VHfUANfVvX) forums (#bug-reports, #feature-requests).
  For a bug, attach a diagnostic report: Settings → System →
  Diagnostics.

## 1.0 "Atlas" (current stable)

The first stable release. What it can do: [README](README.md#highlights).

### Known bugs (fixed in 1.1: nightlies first, then the next stable)

| Area | Bug | Status |
|---|---|---|
| RG28XX | No picture on some units ([#50](https://github.com/nuubos/nuubOS/issues/50)) | Fixed in 1.1 (RC1, confirmed by a user) |
| Ports | GPU timeouts and graphics faults in some 3D scenes of native ports ([#44](https://github.com/nuubos/nuubOS/issues/44)) | Fixed in 1.1 (Mesa 26 with fixes for the H700 GPU) |
| Nintendo DS | Graphics glitches in some games ([#34](https://github.com/nuubos/nuubOS/issues/34)) | Investigating |
| PSP | With automatic frameskip and a frameskip value, some games run too fast | Investigating |
| PlayStation | Some games are not smooth on the RG40XX-V ([#41](https://github.com/nuubos/nuubOS/issues/41)) | Fixed in 1.1 (the CRT effect is off by default since nightly 2) |
| Arcade | Some CPS games show a wrong name | Fixed in 1.1 (nightly 2) |
| Scraper | Some PlayStation games get no cover or information | Waiting for a log |
| Sleep | RG35XX SP: after a whole night of sleep, once no sound and a frozen game | Waiting for a diagnostic report |
| Wi-Fi | RG34XX SP: Wi-Fi does not connect on some units | Waiting for a diagnostic report |
| Web Administration | The Audio page can fail in the first seconds after the console starts | Fixed in 1.1 (nightly 2) |
| Battery | The charge limit (e.g. 90 %) is not respected: the console charged to 100 % with a game paused in the Quick Menu | Fixed in 1.1 (nightly 2: the limit holds on the shown percentage) |
| Wi-Fi | After sleep, the console reconnects to a network you disconnected from | Fixed in 1.1 (PR [#60](https://github.com/nuubos/nuubOS/pull/60)) |
| Emulators | "Get More Emulators" in a system's settings closes without doing anything (it works from a game's settings) | Fixed in 1.1 |
| RetroArch | With Preemptive Frames, the picture is zoomed in after the emulator restarts | Fixed in 1.1 (PR [#61](https://github.com/nuubos/nuubOS/pull/61)) |
| Keyboard | In the first setup, X does not change between lowercase and uppercase | Fixed in 1.1 |
| Updates | On some long-used consoles an update restarts into the old version (damaged settings storage) | Fixed in 1.1 (nightly 2); a console on 1.0.0 with this problem needs a reflash and a backup restore |
| Wi-Fi | Wi-Fi turns itself back on and cannot be turned off (same damaged storage) | Fixed in 1.1 (nightly 2), waiting for a confirmation |
| Library | Ports listed inside the Mega Drive folder (notes files ending in .md) | Fixed in 1.1 (nightly 2) |
| PortMaster | The file patcher's animated background shakes ([#40](https://github.com/nuubos/nuubOS/issues/40)) | Cosmetic, low priority |

More, with workarounds: [Known Issues](https://nuubos.github.io/docs/Known-Issues)
in the guide.

## 1.1 "Beacon" (in development, branch `beacon`)

### Planned

- **First nightly**: every component updated to its latest version, bug fixes, full
  PortMaster support (every port in the catalogue that the hardware can run) and lower
  input lag (button press to picture on the screen).
- **Input lag**: lower on every console, the heavier 3D systems included (first nightly);
  game sound closer to the picture is still being studied (a shorter buffer cost smoothness).
- **32-bit ports**: an armhf runtime for PortMaster's 32-bit ports, and MonoGame games
  ([#53](https://github.com/nuubos/nuubOS/issues/53), PR
  [#57](https://github.com/nuubos/nuubOS/pull/57)); PortMaster detects nuubOS by itself.
- **Graphics**: Mesa 26 for the H700 GPU, for more stable 3D in ports and emulators
  (PR [#54](https://github.com/nuubos/nuubOS/pull/54)); ports drawn straight to the
  screen (PR [#56](https://github.com/nuubos/nuubOS/pull/56)); a PSP option for games
  that read back the picture (PR [#55](https://github.com/nuubos/nuubOS/pull/55)).
- **Library**: a list view next to the cards
  ([#48](https://github.com/nuubos/nuubOS/issues/48)); start a game fresh, without
  resuming from the last save state ([#49](https://github.com/nuubos/nuubOS/issues/49)).
- **Quick Menu**: Wi-Fi and Bluetooth on/off.
- **Nintendo DS**: the two screens swap by themselves when a game needs it.
- **Save states**: confirmation before lowering the number of slots, so states in the
  dropped slots are not hidden by surprise (PR
  [#59](https://github.com/nuubos/nuubOS/pull/59)).
- **USB dongles** for Wi-Fi and Bluetooth, on the consoles that have no radio of their own.
- **Standalone emulators** next to RetroArch, starting with PSP
  ([#46](https://github.com/nuubos/nuubOS/issues/46)).
- **Emulator performance and battery life**, system by system (Nintendo DS,
  Dreamcast, Saturn, PSP, N64, PlayStation).
- **Dreamcast**: the updated Dreamcast emulator back to full speed in the heaviest
  games before the release; its new processor recompiler is still slower than 1.0's
  in some of them.

### Being considered

- Launching external apps from Applications, such as save sync tools
  ([#36](https://github.com/nuubos/nuubOS/issues/36)).
- Themes with your own images and music, beyond the colour Moods.
- A text editor in the file manager, for configuration files and scripts.
- Access to a native app's own menu when the Home button belongs to nuubOS.
- Full game titles instead of file names for MAME, arcade and Atomiswave games.
- Saves and states in a folder per emulator.
- LCD-grid overlays for handheld systems.
- New defaults for the CRT look and scaling.

## 1.2 (planned)

- Better media apps: music, video, photos and books.
- A kids mode, with a simple and safe interface for children.
- A kiosk mode for events and museums: a locked interface with chosen games that
  runs unattended, managed remotely through an authenticated API.
- Save conflicts: if you played the same game on two consoles before they could sync, you
  choose which save to keep. The other one is never thrown away.
- Books: go on reading from the same page on another console, and keep your books on the
  second SD card.
- Raspberry Pi support.
- Miyoo Mini Flip support, with the systems its hardware can run well.
- DraStic for Nintendo DS as an optional emulator that you add yourself; melonDS stays
  the default.
- A game switcher: press the Menu button twice to see your most recent games, each with
  its latest save, and jump straight into another one without closing the current game
  and opening the new one yourself.
- A built-in [RomM](https://romm.app) client: browse and download the games of your own
  server, and sync saves with it. Until then a client can be added as an external
  application.
- Wi-Fi between two consoles with no network around: one opens it, the other joins, for
  netplay and link cable games on the go.
- A USB Wi-Fi adapter in place of the built-in Wi-Fi, for a better signal or steadier
  streaming with a Bluetooth controller. Off unless you turn it on.
- Compressed memory (zram) settings: on or off, size, method, how much is in use, and a
  button to go back to the defaults.
- To be evaluated: Bluetooth for external applications, only for the ones that ask for it
  ([#79](https://github.com/nuubos/nuubOS/issues/79)).
- To be evaluated: optional support for [retroshelf](https://retroshelf.org), a journal of
  what you play across your handhelds. Off unless you link your own account.

## Later

Ideas collected for after 1.1, not yet planned for a version:

- x86-64, for handheld and small PCs.
- PlayStation 2: evaluated in 2026, the H700 is too weak for it; it makes sense on
  more powerful handhelds.
- Experimental refresh rates up to 120 Hz on the consoles whose panels take them, for
  even lower input latency.
- AirPlay audio and screen.
- Rumble on controllers that do not support it in the kernel yet, and rumble sent to
  the PC while streaming.
