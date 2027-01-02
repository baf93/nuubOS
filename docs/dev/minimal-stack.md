# Minimal stack (prototype, branch `minimal-stack`)

Goal (the user, 2026-12-23): one UI and one architecture for every console, the
Mini included, with today's functions. What counts: the time until Home is
**visible** and the **RAM** used. As much as possible comes from caches.

## Design

- nuubUI (the same Slint UI and theme engine) draws by CPU straight to KMS
  (`nuubui-home/src/src/kmsui.rs`, `NUUBOS_UI_OUTPUT=kms`): no compositor, EGL
  or Mesa. Input already comes from inputd, not from Wayland.
- One process, nuubUI: Home, the Quick Menu (its crate as a library, a thread
  with its own Slint platform) and the small compositor in C
  (`nuubos-quick-menu/src/csrc/`). On labwc the Quick Menu is still its own
  program (`program.rs`).
- `screen.c` is the display's only hand: Home or the game on the primary plane,
  ONE full-screen transparent layer above (menu, stream HUD, notifications),
  both in one atomic commit per refresh. Two writers each take a refresh from
  the other (dropped frames with the menu in use, when it was a process of its
  own). A menu picture waits up to 25 ms for a moving game's next one.
- `gamewl.c`: a Wayland server for ONE full-screen client (xdg_shell,
  linux-dmabuf v4, wl_output, an empty seat). Its buffers go straight on the
  primary plane, never composed. RetroArch, PPSSPP and Pocket Native run
  unchanged, Vulkan and OpenGL.
- Boot (user decision 2026-12-24): the still splash (wordmark and motto, no
  animation), then Home as soon as it is complete and usable, from cached
  service data, then live data. No picture of the last Home: it looks usable
  before it is.

## Caches

Rule: caches live on the card, not in RAM, and each has a key that makes it
invalid by itself (content, version or stamp). A cache that is missing, old or
broken only costs time, never a wrong or failed start.

| What | State |
|---|---|
| Last block of libraryd, usersd, regionald, localizationd (`warm.rs`) | works |
| Cover pack | already in the product |
| nuubUI compressed, 24 -> 8.2 MB, unpacked in 0.37 s | works; EROFS would do it without the RAM copy |
| Fonts (index, shaped glyphs), decoded avatar and icons, theme for this panel | idea, measure first |

Rule for the cached user: never the Home of a user who still has to be chosen
(more than one user and login mode `select`).

## Measured (CubeXX, seconds from the kernel's start, one boot each)

| | First nuubUI frame | Home complete |
|---|---|---|
| Product (labwc, Mesa) | - | 8.3-9.3 (ui-ready) |
| KMS, live data, boot animation | 2.79 | ~7 |
| + cached service data | 2.89 | 4.19 (*) |
| + compressed program, CPU at full speed | 2.49 | 3.86 (*) |

(*) 1.5 s of these waited for covers requested before their loader ran; fixed
afterwards. A still 2 MB picture drawn by the first program: 1.08.

- Before Linux: 1.58 with the cached DRAM training after a Restart, 1.86 from
  power off (off ~30 s, 2026-12-23: `ND01` survived, GP6 `0x5a5a0024`, DRAM init
  0.322; the SPL starts 0.28 later), 6.40 without. Still to check: a night off,
  an LPDDR4 console.
- ROCKNIX boots every H700 console with two fixed parameter sets (LPDDR3 and
  LPDDR4 defconfig, 672 MHz); PaperPlane's LPDDR3 set is the same one. Our
  cached values are trained on the console itself.
- Last Home picture on screen: 1.20-1.25 from the kernel's start (5+ starts), so
  ~2.8 after a Restart, ~3.1 from power off. Live Home: 2.57-2.60 (2 starts), so
  ~4.2 and ~4.5. The totals are sums, not filmed from the LED.
- To reach ~2 visible (estimates): smaller kernel 0.3-0.4, Wi-Fi SDIO and
  framebuffer console after Home 0.2, picture before any script 0.1-0.2,
  bootloader 0.1.
- PaperPlane's video, counted from the LED: logo ~1.7, full menu ~2.0; the
  button is held about a second before the LED.
- PaperPlane's newer video (2026-12-24, clamshell, 30 fps, two starts), from the
  red LED: LED no longer red 0.60-0.63, first picture 0.80-0.83, menu
  0.87-0.90. The button is held ~2 s before the LED in the first start. Their
  public sources (0.1.0, 2026-12-21) say "under 2 seconds" and show no change
  that explains it: probably not published yet.
- Their U-Boot options we do not have: `SYS_MALLOC_LEN` 4 MiB, no stored
  environment, no network, USB, bootstd, no AXP regulator driver. Ours needs
  fatload/fatwrite, `env import/export` and setexpr for the A/B slots.
- `/dev/random` is ready only at ~1.8 s and nuubUI's hash maps wait for it:
  the saved seed has to be loaded first.
- Kernel, still to cut: Wi-Fi SDIO probe 150 ms, framebuffer console 60-80 ms.
- Planes: three can be used on the panel's CRTC; a translucent ARGB overlay
  over the primary works (`proto/minimal/planes.c`, plane state checked, not
  yet looked at on the panel).
- RAM (PSS): product Home 122 MB + Quick Menu 72 + labwc 38 = ~231; prototype
  with two processes ~118-126; one process without 2 MB pages and with two
  malloc arenas (`kmsui.rs` `lean()`) 87, measured right after the start (later
  zram makes PSS look smaller: add SwapPss). Goal: 40-50.
- Large redraws take 30-45 ms (~25-30 fps): to be made faster.

## The overlay plane on DE33

Only the layer's *address* waits for the vblank; enable, disable, size and
position act at once, in the middle of the picture. Turning the plane on and off
with the menu flashed at random, always in the lower part (below the beam). With
the layer always on, transparent when empty, the flashes are gone (user's check,
CubeXX, 2026-12-23). `NUUBOS_OVERLAY_OFF=1` brings back the off-when-empty way.
Since 2026-12-28 the kernel turns UI layers on and off right after a vblank (0135),
so an empty layer could go off now (not tried); what the always-on layer costs in power and bandwidth is not measured.

## Games without labwc (CubeXX, QA profile, 2026-12-23)

Work: GBA (mGBA, Vulkan and GL), PS1 (PCSX ReARMed, Vulkan), PSP (PPSSPP
standalone, Vulkan). Also pause and Quick Menu over the game, menu with volume
and a notification together, the closing splash, back to Home.

Same GBA game, Vulkan, 12 s windows, one run on the minimal stack and the
quietest of four on the product (the earlier ones had boot-time work running):

| | Minimal | Product (labwc) |
|---|---|---|
| Emulation speed | 60 | 58-60 |
| CPU, all four cores | 8.4 % | 13.8 % |
| Memory available in game | 564 MB | 466 MB |

An indication, not a benchmark: `early.sh` set the performance governor then,
and the clocks were not recorded.

## Input delay and frame rate (when a game may start its next frame)

Measured on the CubeXX, QA profile, 2026-12-23, same script on both, schedutil on
both, product measured at 2 min of uptime. Press to picture with
`tools/latency` (n=25-30, random phase: 8.3 ms of it is the wait for the next
refresh at 60 Hz, which nothing removes):

| | Product (labwc) | Minimal |
|---|---|---|
| NES, Vulkan | 23.3 ms | 13.8 |
| PS1, Vulkan | 22.7 | 15.8 |
| PSP, PPSSPP standalone | 79.0 | 25.8 (median 20.3, max 72) |
| Crazy Taxi slot 9, new pictures in 10 s | 433, 534 | 516 (performance), 436 |

Crazy Taxi varies as much between runs as between systems: no gain shown. The
2026-12-22 figures in input.md for labwc were lower (12.5, 15.6, 56.6 ms).

What it took, each found by a wrong version first:
- Callback when the picture is on screen: CPU and GPU take turns, Mario Kart 7
  (GL) 30-48 fps. A client must be able to go on at the vblank its frame missed.
- Holding back the callback of a picture that already waits: two pictures every
  three refreshes, a steady 40 fps. Always at the vblank: 58-60, but the extra
  picture then never leaves the queue (more input delay, felt by the user).
- Now each frame's cost is measured (callback to the end of its GPU work, a sync
  file exported from the buffer; 3 outliers in 64 let go). It fits in a refresh:
  callback at next vblank - cost - 2 ms. It does not: callback at each vblank.
- A Vulkan client with two images starts its frame when it gets an image back,
  not at the callback: the buffer that left the screen is returned with the
  callback (26 -> 16 ms on PS1).
- RetroArch's own automatic frame delay fights with this: off
  (`video_frame_delay_auto = "false"`; in the tests by a wrapper, to be done in
  emud on this stack).
- Margin 500-2000 us: no difference beyond the noise; 2000 kept.
- A client that has left the screen still needs its callbacks, or RetroArch hangs
  ~20 s when it closes.

Menu, volume and scrolling over a GBA game: 60.0 fps, no missed refresh.

## Tested on the console, and not yet

Good on the CubeXX (2026-12-26): games, ports and KOReader (PORT-1, PORT-3),
sleep (PWR-1), a crashed game, the profile picker, videos (MIN-5), the Terminal
(TERM-1). Two faults found: the Terminal ended at once, foot wants a clipboard
(`gameclip.c`, copy and paste between programs, no drag and drop); screenshots
of a moving picture were torn (`nuubos-screenshot` now copies the whole buffer
and again if the plane changed picture meanwhile).
Moonlight's video was refused (`tools/moonlight-vdec`: "import failed"), two
faults: the DE33 driver listed no NV12 (labwc composed it with the GPU), kernel
0128 adds it with the planes' colour unit; and gamewl asked for the plane's
formats before the display was lit, now when a program connects. H.264 720x720
and 640x480 and HEVC 1280x720 at 60: 900 of 900 pictures, no GPU. Test: MIN-6.
Screenshots mix the planes in software; the colours on the panel itself were
checked by eye on the CubeXX (H.264 720x720 bars, 2026-12-26).
A start with the profile picker (BOOT-8), a USB keyboard and mouse (KBM-1) and
Steam Link's own pages (streaming-media.md): checked 2026-12-26.
Not yet: HyperSleep during a game, casting and streaming to a real receiver or
host, HDMI, an update from nightly 4, panels other than 720x720, a crash of
gamewl. BomberPibe ended by itself once at its first start, then 20 good starts:
PORT-3 now keeps the port's log.

## Prototype traps

- `/run/nuubos/ui-control` is made by `nuubui-home-session` in the product;
  without it Home's picture is not saved at shutdown.

- The process must be called `nuubui-home`: the shutdown stops it by name, and
  otherwise USERDATA stays busy and is left dirty.
- `early.sh` mounts USERDATA without the product's check; a real version must
  keep it.
- Tools: `proto/minimal/` (`build-home.sh`, `early.sh` = one test boot that
  restores the normal inittab first, `build-screen.sh` = csrc as a shared library in seconds, `shot.c`, `shotplanes.c`, `planes.c`, `floor.c`).

## God of War, crowded scene: what limits it (2026-12-23, CubeXX, minimal stack, GL, 1416/600 MHz)
- 34-40 VPS. EmuThread is runnable 98.5 % of the time (4644 samples at 33.8 VPS: blocked in 1.5 %) and has 90-93 % of a core; the other 6-8 % goes to other threads and interrupts (~900 preemptions/s). The machine as a whole is ~43 % idle. The compositor thread is at 1-2 %: not the limit.
- Alternated live, 4 rounds each: EmuThread alone on cpu3 = no gain (39.6 vs 39.7 VPS); nice -15 + autogroup -15 = same CPU share (93 %), its VPS difference is inside the scene's own movement (the free runs alone span 37-56). No scheduling change adopted. A verdict within a few % needs a saved state of the scene.
- Background load during the game: PipeWire + audio threads ~10-14 % of a core, GPU job interrupts and workers ~5 %.
- The sleeps seen in EmuThread are PPSSPP's own pacing in the light moments, not lost time.

## Cadence for 30 fps clients, audio wakeups (2026-12-23, CubeXX, QA)
- `beat_*` in gamewl.c: a client that draws every 2nd refresh (a 30 fps game) gets no picture shorter than two. On by default since 2026-12-25 evening (`echo 0 > /run/nuubos/gamewl-cadence` turns it off, read every 2 s). It was off because it lost pictures: one that came late (GPU at its limit) pushed every next one a refresh on, until one arrived while another waited and was dropped (13 of 150 in the host test, 116 stays of 4 refreshes in 10 s of God of War). Now one picture can queue (`later`), and while it does the one before goes at once. Host test `tests/screen.sh`, console test EMU-13. **Only for a client that goes at its own pace (no frame callback asked: PPSSPP with its low latency present).** RetroArch waits for our callback: held back once, it could not show that it can do more, and a game slow for its first second (32 pictures) stayed at 30 for good, DKC 30 of 50 fps, GBA, SNES and NDS on the user's profile, 2026-12-25 evening; emud then took it for a lack of power and gave every game the full clock. Host test "a 60 fps game slow at its start"; EMU-1 now asks for the full speed (it asked for fps > 0).
- Need for Speed (PSP, 30 pictures/s): pictures of one refresh 0-5 every 2 s with it (the 5 in a load), 0-4 without; most windows are regular either way. Commit to screen ~18 ms with it, 7-12 without: not worth it yet. The trim that should give the refresh back (CALM pictures with > 4 ms to spare) did not bring it down: look there first.
- God of War, slots 1-3 and its start: ~40 VPS with one frame skipped = 20 pictures/s, one every 3 refreshes; the cadence rightly stays off.
- PipeWire runs PPSSPP's graph at 344 cycles/s (128 samples at 44.1 kHz), RetroArch's at 188/s. Audio threads, % of a core: PPSSPP 11.7 -> 4.8 (quantum 512) -> 3.2 (1024); GBA 3.9 -> 2.4 -> 1.5. fps unchanged. Price: ~8 ms more sound delay for PPSSPP at 512, ~5 ms for RetroArch.
- `clock.min-quantum` 256 through pw-metadata does nothing live. PIPEWIRE_LATENCY in PPSSPP's launcher: nothing seen, but the bind mount of the changed launcher was not confirmed: repeat. Next: PPSSPP's AudioBufferSize.

## Plan (agreed with the user, 2026-12-24; work resumes after nightly 4)
Target: nightly 5 (user, 2026-12-24; replaces "no nightly 5" in open-items.md).
DraStic and the Mini Flip's emulators wait for 1.2.

Decisions: the UI is drawn without the GPU on every console, one code base; the
GPU is for games only (kept in reserve for the UI, e.g. HDMI, if the
measurements ask for it). Splash still, as today, track included (it is also
the divider). RetroArch: full on H700; on the Mini Flip RGUI and no GL/Vulkan.

1. RAM: UI 87 -> 40-50 MB, only menu/volume/notifications kept during a game,
   services on demand, a 128 MB limit simulated on the CubeXX.
2. Home without the GPU: 60 fps and power against the GPU version, heaviest
   themes, 720x720 and HDMI.
3. Missing functions: keyboard and mouse (`gameinput.c`), shared memory and
   subsurfaces, on-screen keyboard, video, ports (X11 too), streaming, night
   light, casting and screenshots.
4. Displays: HDMI (hotplug, modes), RG28XX rotated, 640x480, 720x480.
5. Before anyone else gets it: normal boot with the card checks, automatic
   fallback to labwc, HyperSleep in a game, crashes, user picker, updates, QA
   tests, merge with beacon.
6. Beside these: boot toward 2 s, RetroArch's auto frame delay off in emud, PSP
   latency peaks, PPSSPP audio wakeups, cost of the always-on menu layer.

Mini Flip: SigmaStar SSD202D, 2x Cortex-A7, 128 MB, no sign of a 3D GPU, a 2D
engine (MI_GFX: copy, scale, blend) that needs SigmaStar's kernel drivers.
First question with the console in hand: their kernel or a newer one. Copying
and scaling pictures should go through one place in the code.

## Written on the host, not on the console yet (2026-12-24)
`nuubos-quick-menu/tests/screen.sh` (QA HOST-1) runs csrc/ on a fake 60 Hz
display with a real client, address and undefined behaviour checks, then
Xwayland without GPU. Passing there:
- Windows drawn by the CPU (`draw()`): copied into 3 buffers of ours at most,
  subsurfaces blended, `wp_viewport` sizes. For the terminal and X11 ports.
- A dma-buf in a subsurface goes straight on the plane, placed and scaled by the
  display (`screen_show_at`), NV12 where the primary plane reads it. For
  Moonlight.
- `gametext.c`: text-input-v3 and input-method-v2, so `ime.rs` stays the same in
  both stacks (it finds our socket by itself when WAYLAND_DISPLAY is missing).
- `gamecurve.c`: wlr-gamma-control for nuubos-nightlight, on the CRTC's
  GAMMA_LUT in the same atomic commits.
- Keymap and focus of `gameinput.c`; NOT its devices (uinput needs root).
- `late-frames` beside the socket: emud leaves RetroArch's auto frame delay off.
  A fallback to labwc in the same boot must remove it.
Trap: `wl_shm_buffer_begin_access` aborts when two pools are open at once.
To check on the console: NV12 and scaling on plane 41, its colours against
labwc, the terminal's speed (each picture is copied whole), devices, night light.

**Memory given back during a game** (run on the PC). When the game's first picture is on screen, `kmsui.rs` frees Home's
picture and its two display buffers (~6 MB at 720x720) and `library::lend_covers`
drops the decoded covers (up to 64 of ~460 KB); the cards keep their places.
Covers are asked for again when the game is closing (`home_window_shown`), the
picture when the screen comes back, drawn whole once. `screen.c` wakes Home only
at the hand-over, no longer at every frame of the game.

**`nuubos-ui-direct`** (nuubos-recovery; opt-in: `nuubos-ui-direct on|off|status`,
file `/state/ui-direct`): `nuubos-ui-launch` tries it before labwc, so the normal
boot scripts and card checks are used. labwc instead: safe mode, two failed
starts in a row. labwc in the same boot: exit code 78 (the
display cannot be taken), three crashes, no Home within 30 s. A start is good
after 20 s of Home or an orderly restart; reasons are in
`/state/recovery/history.log`. Test: `nuubos-recovery/tests/ui-direct.sh`.
To check on the console: a real fallback of each kind, stop/start.

**Shutdown without a black frame**: `nuubos-lifecycle-finalize` sends SIGUSR2 to
nuubUI as it does to labwc (its patch 0007). `screen.c` ends the commit on its
way, drops DRM master and shows nothing more; its last picture stays until
`nuubos-splash --handoff` replaces it, then the process is killed.

**HDMI** (`screen.c`; the policy of `nuubos-wl-output-apply`, which does nothing
here but ask for another look after a new TV Signal):
- A TV wins over the panel, at the start and when plugged in later (kernel
  uevents; the slow EDID read is on its own thread, no frame waits for it). Its
  preferred mode up to 1080 lines, or 480i/576i from TV Signal.
- Pictures of at most 720 lines, scaled by the planes: Home, menu and games are
  drawn at 1280x720 on a 1080p TV. The menu's plane there is UI channel 8, above
  the primary; it scales since kernel patch 0130 (`scales()` asks with a TEST_ONLY
  commit). Until 2026-12-26 the menu went on VI channel 1 put on top: it shows a
  picture's alpha as its red (menu, notifications and closing screen red with
  lines; the white performance text looked right). The alpha mode, format,
  scaler mode and filters did not change it, and Allwinner's two-screen
  table gives the second screen channels 2 and 8 only.
  On its first start (2026-12-26, a warm restart right after live tests that wrote
  scaler and mixer registers through /dev/mem) channel 8 showed still vertical
  lines in menu and notifications. Gone on 2026-12-27 after a power off: right
  with the TV plugged in later and with a restart with the TV attached, same
  registers. It came back red after a HyperSleep: the scaler's
  coefficients were lost (platform.md, kernel 0133), likely the same here. TOP 0x144 bit 8 and TV0 0x04 =
  c8001000 are no sign of it: set in a good start too.
- Start with a TV attached: the splash reads the TV's modes and draws at 1080p, and
  still had the display when Home was ready. Home ended ("Permission denied", "not
  lit") and was started again: 2.53 s. `screen_start()` waits for the display (3 s
  at the most): 1.65-1.94 s, three starts, 2026-12-27. Tests: plug.sh, BOOT-1.
- Scrolling on a TV (2026-12-27, MIN-4, pictures late in 5-6 s before -> now):
  Kapow 30 -> 0, Lounge 20 -> 0, nuubOS 5 -> 0. The picture of each step draws almost
  the whole screen, 25-35 ms. Not the clock (the same at `performance`). What it took:
  - a third buffer on a TV only (3.7 MB; `kmsui.rs` `queue()`): a finished picture is
    handed to the display's thread (`screen_waiting()`), that shows it by itself. The
    same with Home showing it changed nothing: Home is busy drawing just then.
  - the theme's background compiled at 1280x720, not 1920x1080: it was scaled at each
    drawing (10.8 against 2.3 ns a pixel) and took 6.2 MB instead of 2.7. Themes
    installed before are made smaller once (`fit_background`).
  - backgrounds, gradients and edges in blocks (i-slint-renderer-software 0004).
  The copy to the display (3.8 ms for 1280x720) is bound by the memory: four threads
  make it 2.6. Home's own memory with a TV: 39 MB (covers are 1.8 times larger), limit
  44 in MIN-1; in a game the panel's limit holds. `late` is counted by the display's
  thread now (`screen_late()`): Home saw a flip only after its drawing.
- An IOMMU page fault (`master 0, dir rd`) exactly at the end of a 720p buffer, at a
  start with a TV or when a 1080p video ends: the DE33 takes sizes at once and the
  address a frame later, and the smaller picture was read with the bigger one's
  size. Kernel 0131 (2026-12-27); not on the panel, where a picture does not end at
  a page. Not the cause: buffers freed too early, the IOMMU's read-ahead. Tests:
  BOOT-2, MIN-5.
- A plug that touches more than once, or a TV that goes away for a moment when it
  gets a picture, changed the display up to three times. `settled()`: a new TV is
  used once nothing was said for 300 ms and its own modes are read (else a guess
  after ~1.5 s); in the 6 s after a change a TV that is gone has 2 s to come back.
  Unplugging later goes to the panel at once.
  After a sleep the TV is not back yet at the first look: Home went to the panel
  and then to the TV again (user, 2026-12-27). The first event after a sleep
  (boot time ran ahead of monotonic time) waits 4 s for it. Test plug.sh.
- The change happens between two commits. The last pictures are shown again at
  once on the new display; Home and the game get the new size (`wl_output.mode`,
  a new configure) and draw anew. A menu open at that moment stays until it
  closes. A picture too big for the panel is scaled down until the next one.
- TV first and then the panel off, the panel the other way round: they share a
  clock (platform.md).
- The video player (app id `nuubos-video`) is told the TV's own size and its
  picture goes to the plane as it is; everything else stays at 720 lines.
- To check on the console: the cost of CPU drawing at 1280x720, a TV in standby, 480i/576i, a game
  running while the TV comes and goes, sound following it.
- Test: `nuubos-quick-menu/tests/plug.sh`, screen.c against a made-up H700 (which
  planes scale, bouncing plugs, dead framebuffers, displays not there, DRM master).

**A second plane for the picture on the panel** (`spare` in `screen.c`): the
panel's primary plane (UI channel) neither scales nor reads NV12, VI channel 0
below it does both. A picture that needs it goes there and the primary is off,
in the same commit; the next ordinary one goes back. So a video (Moonlight) on
the panel needs no GPU. To check on the console: a flash at the change (DE33
turns a layer off at once, not at the vblank).

**Panels on their side** (RG28XX; upside down too, for a Mini Flip): no plane
turns a picture, so every buffer is written the panel's way (`screen_turned()`,
Rust: `screen::Turn`). Home, menu and CPU windows turn while they are copied. A
game's picture is turned once by the GPU (`gameturn.c`; EGL is loaded only on
such a panel, as much work as labwc has there today). Checked with the PC's GPU
(`tests/turn.sh`); the way through `gamewl.c` needs an RG28XX.

**Screen casting** (`gamecopy.c`: wlr-screencopy v3, nuubos-cast's session):
the picture on the plane and the menu's layer are read by the CPU and put
together on a low-priority thread; the game's buffer is given back only then.
Nothing is copied while the screen does not change. Measured on the CubeXX
(2026-12-26, fake DLNA receiver): 61 ms a picture, 16 fps, with the performance
line on. Two uncached buffers of 2 MB were read each time (21 ms each with
`memcpy`; `ldnp` 14.7 ms, `ld1` 51 ms). Now `ldnp`, straight into the client's
memory, and the menu's layer only when it changed (`menu_changes`): 39 ms, 26 fps
(labwc: 19). On a TV (1280x720) it stayed at 13 fps until 2026-12-27: the copy
takes 31 ms and converting + encoding 42, but one after the other. The session
asked for the next frame, then encoded, and only at its next poll read the size
and sent the buffer. `capture_start()` (nuubos-cast) now sends it at once, so
both run together: 22.5 fps. "capture" in its pipeline line is the whole wait,
not the copy. Test: CAST-1.

With this every Wayland interface our programs ask labwc for is there.

**Screenshots** (`nuubos-input/src/screenshot.c`): all planes of the display are
put together (place, scale, alpha, NV12, `zpos`), upright on a turned panel.
Reading only the primary plane, it missed the Quick Menu, and so did Theme
Studio's live view. Test: `nuubos-input/tests/screenshot.sh`.

**The menu's plane rests** (`kms.rs` `rest()`): 3 s after the menu and
notifications are gone one of its two buffers is freed. The plane stays on: turned
off too (`screen_menu_rest`), it came back with white flashes in the lower part of
the screen at notifications (user, CubeXX, 2026-12-25; "The overlay plane on DE33").
Turning it off needs the kernel to do it right after a vblank.

## Slint, lighter (2026-12-24, measured on the PC only)
Two patches in `patches/packages/`, applied by `nuubui-home.mk` (the hook has not
run in Buildroot yet):
- `i-slint-renderer-software` 0001: a large region is recorded once and drawn in
  horizontal bands by up to 4 threads (2 over a game, small regions by one;
  `NUUBOS_UI_THREADS=n` to compare); pictures are blended 8 pixels at a time.
- `i-slint-core` 0003: the walk over every `if`/`for` of the window, at each
  frame, is skipped while nothing it read has changed (29 % -> 4.5 % of a
  frame's time); dependency nodes are reused.
- `i-slint-renderer-software` 0002: `clip` with round corners (the corners' pixels
  are kept and put back around the curve). 0003: `transform-rotation` and
  `transform-scale` (what is inside is drawn on a layer, then placed turned) and
  linear gradients from one table (diagonal ones had a line in them).
  Regenerate the last one with `proto/minimal/slint-patch.sh sw`.

`kmsui.rs`: a picture slower than 11 ms is begun while the last one is on its
way (else it misses every second refresh); no pixel is copied twice; free memory
goes back to the system after 300 pictures and 3 s of quiet. Decoded covers are
kept up to 1/64 of the RAM (6-16 MB). The splash's picture is dropped after boot.

Trap: a Slint `Image` that is only `visible: false` keeps its last picture, also
after its `source` has changed (a hidden binding is not evaluated). Use `if`.

Results on the PC, nothing tried on the console yet: a scrolling frame 1.55 ->
0.65 ms with 4 threads (1.2 with one); nuubUI's own memory 33.7 -> 26.7 MB at
Home, 44.5 -> 28.3 on a TV, 14.4 in a game (25.2 before the fix below); 2 wakeups
a second at rest. Same pixels as before at 640x480, 720x480, 720x720 and on a
TV that comes and goes, with the 11 ms path forced too.

Two faults found by a made-up game (Xwayland) in `pc-run.py`, both fixed:
- Covers given back for a game stayed in memory: Slint lets go of what the last
  picture used only when it draws again. Home is drawn once more, not shown.
  Their shapes are kept, so no row slides when they come back.
- Without a render node `gamewl.c` did not start at all: no game on a console
  without a 3D GPU. Now CPU windows, and dma-bufs through version 3 (no GPU named).
- CPU windows (terminal, X11 ports) ran at 30 fps: their cost was never learnt,
  so each callback left 2 ms for the client's frame and our copy. `draw()` learns
  it now: 57-60 fps in all runs.

**RetroArch without a GPU** (its patch 0020, `video_driver = wayland_shm`, run on
the PC): the CPU draws the bezel (shared `nuubos_bezel.h`), the picture as the
sharp filter does (or Smooth), RGUI, messages, the performance line, save state
pictures, all turns, a TV that comes and goes. 0.3-0.45 ms a frame on the PC at
640x480, plus our copy to the display. emud uses it, with RGUI and no shader, when
`/dev/dri/renderD128` is missing; RetroArch builds without EGL then.
CRT and LCD Grid are drawn by the CPU too (`NUUBOS_RA_FILTER`, set by emud, theme
strength included): at most 3 of 255 levels away from the shaders' formulas on
five pictures (`pc-filter.py`, needs numpy); CRT takes about twice the sharp
filter's time. The Video Driver row is hidden. Missing there: the cores that draw
with GL (N64, PSP, Dreamcast), touch overlays.
PC: `pc-build-ra.sh`, then `pc-ra.sh` from a `sh:` step of `pc-run.py`
(`pc-core.c` is the made-up game).

On the PC without the container (`proto/minimal/`): `pc-build.sh MAIN_TREE` builds
nuubUI natively, `pc-run.py MAIN_TREE STEPS` runs it on a made-up H700 display
with made-up services and presses buttons, measures and takes pictures (`tv`,
`panel`: the TV comes and goes); `pc-heap.*` says who holds the memory,
`pc-prof.*` where the time goes. `slint-patch.sh sw|core` makes the patches again
from the working copies. One pc-run at a time. An A53 is 5-6 times slower.

## A smaller kernel (fragment 1 in use since 2026-12-24)
`board/nuubos/platform/h700/linux-small-1.fragment` is in
`BR2_LINUX_KERNEL_CONFIG_FRAGMENT_FILES`; `-2.fragment` is not enabled. On the CubeXX:
0.12 s less before Linux; Wi-Fi, Bluetooth controller, sound cards, USB hubs, GPU,
CEC and sleep checked. Not yet: USB and Bluetooth devices, HDMI, ports. Wi-Fi lost
at wake was first blamed on it, the full kernel does it too (platform.md, "Wi-Fi
gone after a sleep"). Sizes are the sums of the objects of the finished 7.4 build:

| | Built-in objects | Options `=y` | Start functions |
|---|---|---|---|
| Today | 18.1 MB (`Image` 21.0) | 1671 | 774 |
| 1: hardware the H700 has not (NAND, NFS, SMMU, TPM, other SoCs), features the A53 has not, workarounds for other cores, server memory | 14.7 | 1288 | 613 |
| 1 + 2: gamepad, video and USB storage drivers as modules, no BPF programs, no text console | 12.8 | 1224 | 549 |

- `linux.config` still lists ACPI, KVM, Xen lines: leftovers, Kconfig drops them.
- `PWRSEQ_SIMPLE=m`: the Wi-Fi card's controller waits for that module, so its
  150 ms can go after Home. Something must load it then (S44), or no Wi-Fi.
- To check on 2 as well: Wi-Fi, Bluetooth, every gamepad family, USB
  storage and audio, SMB, video, ports (squashfs, loop), sleep, HDMI, TV Signal.
  BPF off: PortMaster and Pocket Native. Do not remove: COMPAT (32-bit ports), SCSI
  (USB storage), CGROUPS (portsd), DEBUG_FS (tests), `/dev/fb0` (S00/K11 splash).

## First run on the console (CubeXX, 2026-12-24, nightly 4 + this branch, kernel with squashfs zstd)
Seconds from the kernel's start to Home on screen (one or two starts each, +-0.1);
add 1.58 before Linux with Fast Startup:

| | Home | + 1.58 |
|---|---|---|
| Nightly 4 (labwc, ui-ready) | 7.53 | 9.1 |
| Home first, everything else beside it | 7.12 | 8.7 |
| The rest of rcS waits for Home (S05nuubos-ui-first) | 4.51 | 6.1 |
| Home started from S03, before USERDATA; Wi-Fi modules after Home | 3.76 | 5.35 |
| Full speed and read-ahead from rcS, USERDATA beside S03 (storage-early.sh) | 3.52-3.60 | 5.1-5.2 |
| The same with the default theme and the library of who signs in | 3.33 | 4.9 |
| Home before every script (nuubos-first), panel, Wi-Fi card and USB hosts out of the kernel's way | 3.04 | 4.6 |
| Program read ahead, charger asked through the power chip only | 2.70-2.82 | 4.3-4.4 |

- Alone, cold caches, Home takes 1.7 from its start; beside the services 4.3. The
  price: the services come up about a second later than in nightly 4 (libraryd 6.7-7.4).
- Next limit: the card. SD1 runs at 50 MHz without UHS (at most ~25 MB/s), so
  every MB before Home costs ~0.04 s: kernel 11 MB, nuubui-home.sqfs 10 MB.
- Kernel, start to the first script 1.06: SDIO card 0.145, text console 0.05, SD card
  init 0.04, init's own steps (inittab) ~0.3.
- RAM (PSS): Home + Quick Menu + compositor 79-83 MB against 221; available
  666-692 MB against 441. Heap and anonymous 57 MB of it.
- `ui-direct.log` is a link to /dev/null: read `/proc/<nuubui-home>/fd/2`.

## Home before every script (2026-12-24, second round on the CubeXX)
- `nuubos-first` (nuubos-recovery `first.c`, first line of /etc/inittab, put there
  by post-build.sh) mounts /proc, /sys, /run, /tmp and STATE, decides who is
  signed in as S03 does, gives the kernel the seed of S01seedrng and runs
  `home-first.sh`: splash, `nuubos-ui-launch`, then USERDATA. rcS calls
  `S05nuubos-ui-first start` before its first script and waits for ui-ready (3 s at
  most). Not in order = nothing started, the usual way: STATE not closed or with
  errors (superblock), update on trial, rollback, reset, initial setup, safe mode,
  diagnostic mode, two failed starts, switched on by the charger, labwc. Test:
  `nuubos-recovery/tests/first.sh`.
- Without the seed Home waited 1.6 s for the kernel's random numbers (ready at
  3.3 s): S01 used to run before it.
- Small files behind 10 MB of read-ahead wait for all of it: 0.5 s for
  `nuubos-charge --check`. Read ahead the small ones first.
- Kernel: panel power-on 0.28 s inside the DRM probe -> work queue (patch 0122);
  `PWRSEQ_SIMPLE`, EHCI and OHCI modules, loaded by S02nuubos-probe. The Wi-Fi card
  exists only after `modprobe pwrseq_simple`, and `wifi-probing` stays until
  wlan0 is there: without either there is no Wi-Fi (seen once, saved through ADB).
- The kept library is one per user (`library-<id>`): with another user's, Home
  waited the whole 1.5 s for covers. Looks like a slow theme; it is not.
- What is left inside Home is reading: from its first line to the theme 0.77 s at
  boot, 0.26 with the files in memory. Its first screen touches 10 of 25 MB
  (code 8.3 of 17.5, constants 0.6 of 4.9), scattered: 70 % of the 64 KiB blocks.
  Built for size (`SMALL=1 build-home.sh`): 26.1 -> 19.3 MB, 10.5 -> 8.4
  compressed, 0.1 s earlier but slower drawing, no gain in all: the drawing
  code would have to stay at full optimization.
- By hand on a console: the kernel is `lz4 -9 --content-size` (not `-l`: U-Boot
  refuses it and starts the other slot), new modules need a new `modules.dep`, and a
  new `nuubui-home.sqfs` is used after a restart only (the old one stays mounted).

## Boot order (2026-12-24, with `nuubos-ui-direct on`)
- `S05nuubos-ui-first`: Home starts as soon as STATE and USERDATA are mounted,
  before udev, the modules and every service, from the cached blocks; inputd and
  statusd start with it (buttons, clock, battery: they need only /dev and /sys,
  their own scripts find them running). CPU governor `performance` until ui-ready
  (S50 puts the old one back). Nothing changes with labwc (S13).
- Not when the charge screen comes (`nuubos-charge --check`, exit 10): S13 then.
  If it fails before udev is up, labwc waits for S13 (`/run/nuubos/ui-first`).
- Who is signed in comes from `/run/nuubos/user/active` (S03 writes it), not from
  the cached block, which is of the last session. Another user than the cached
  library's: the splash stays until libraryd answers.
- Games and applications started before their service is there wait for it on
  their loading screen (`warm::wait_for`): until it answers (a connection, not the
  socket's file), 20 s at most and 5 s after `/run/nuubos/booting` is gone. S50
  removes that file while S47/S49 services are still coming up in the background:
  measured 2027-01-02 on the CubeXX, `booting` gone at 5.6 s, emud at 5.4-6.1,
  libraryd at up to 7.2. A launch waits for libraryd too: emud and portsd ask it
  what the game is and refuse at once without it ("The game could not be started").
- The program compressed (EROFS since 2026-12-25, `nuubui-home.erofs`, no loop device): `/usr/lib/nuubos/nuubui-home.sqfs` (post-build.sh, zstd,
  64 KiB blocks: 23.1 -> 9.4 MB), loop-mounted by `nuubos-ui-direct binary`. Unlike
  the copy unpacked to RAM of the prototype its pages can be dropped. A plain
  `/usr/bin/nuubui-home` newer than it (a deploy) wins. Kernel: SQUASHFS_ZSTD,
  FILE_DIRECT, one decompressor per CPU.
- Tests: `nuubos-recovery/tests/ui-first.sh`, `ui-direct.sh`, warm.rs. On the PC
  (`pc-run.py -w DIR -l SECONDS -u USER`): Home complete with no service up.
- To check on the console: times (rcS writes each script's, diagnostic mode),
  what S00-S04 cost now that they are all Home waits for, HDMI, charge plug-in
  start, picker with several users, the first start after a flash.

Fast Startup becomes the default after nightly 4 (user decision, 2026-12-24).

## A smaller boot loader (2026-12-24, on the CubeXX)
`uboot-small.fragment`: malloc area 64 -> 8 MiB (U-Boot writes zeros over all of it
at every start), no stored environment (`uboot.env` was looked for and never
there), no network, USB, EFI, bootstd, unused commands. 387 -> 312 options `=y`,
771 -> 541 KB. SPL, DRAM, power chip, watchdog, A/B slots (FAT write, env import /
export, setexpr, sysboot) stay. Before Linux 1.46 -> 1.31 s with the small kernel.

U-Boot's own times: add `uboot-timing.fragment` last (patch 0016, measuring build
only), then `/proc/device-tree/bootstage`. Seconds since the SoC's reset:

| | Before | Small |
|---|---|---|
| U-Boot proper begins (SPL, DRAM 0.32, TF-A before it) | 0.71 | 0.62 |
| after relocation | 0.83 | 0.69 |
| boot command begins | 0.93 | 0.76 |
| kernel read (8.6 MB) | 1.31 | 1.16 |
| kernel unpacked | 1.37 | 1.22 |

By hand: read back what was written before restarting, keep the old 1016 KB from
offset 8 KiB. Checked: restart, 6 RTC sleeps. To check: start from power off,
HyperSleep, both slots, a trial slot that fails, every DEVICE's tree.
`pc-uboot-config.py` tells whether Kconfig takes a fragment.

## The link order (2026-12-24)
Home read all of its 10.5 MB image at every start: the 4,800 functions of the
first picture (of 29,000; 5 MB of 17.5) were spread over the whole program.
`package/nuubos/nuubui-home/src/order.ld` puts them first, `home-image.py`
(post-build) writes which bytes of the image a start needs (`nuubui-home.hot`,
2.7 MB) and `nuubos-first` reads those ahead. Theme ready 2.31 -> 2.02 s.

To write the order again (after large changes; an old one only costs some speed),
with the build's own program, which keeps its symbols in the build directory:
1. `order.py addresses NM PROGRAM > a.txt`, build `tools/fntrace/fntrace.c` static;
2. on the console a script `exec fntrace a.txt OUT PROGRAM` as `NUUBOS_UI_BIN`, UI
   restarted; one trace per theme, in the last one walk through Settings and the menu;
3. `order.py order NM PROGRAM OUT... > order.ld`.

Since 2026-12-25 from the pages instead, simpler and exact: `tools/fntrace/pages.py`
on the console (nuubUI stopped, debugfs mounted) `> P`, then `order.py pages NM
PROGRAM P > order.ld` and `order.py libraries NM PROGRAM P > libraries.hot`.

## What else a start waited for (2026-12-24)
- Covers: every decoded one rebuilt the whole Home. With 100 of them and nothing
  else slowing the decoders the first picture came after 2.5 s. Now all that
  arrive within 40 ms are shown together (also on labwc). The first four of
  Recently Played are kept ready to draw on STATE (`covers-<user>`, 1.8 MB,
  written only when they change): USERDATA answers late. Since RC2 `kept_wait()`
  writes them 1 s after a change (8 s while starting) and `whole()` never a partial file: a
  start without them took 0.55 s more (the 2.67 s of BOOT-7 after the RC1 update).
- A user's own picture (profile avatar, on USERDATA): Home waited for the card to
  show it, 0.6 s, whoever signed in (every user's picture is loaded). Found 2027-01-02
  on the CubeXX: BOOT-7 2.6-2.7 s since a user had one. A copy of up to 1 MB is kept on
  STATE (`avatar-<user>.<ext>`, `warm::keep_avatar`, written only when it changes) and
  read only until the card is there.
- The kernel's text console lit the display before the root was mounted, 0.2 s:
  `fbcon=map:1`. `nuubos-splash` lights it, beside Home's start.
- fontconfig, 0.25 s in the display's opening: its files are read ahead.

CubeXX, restarts, kernel seconds: init 0.37, Home's process 1.0, main 1.24,
display 1.45, window 1.61, theme 1.82, shown 2.21-2.28; +1.44 before Linux = 3.7.

## Home before init (2026-12-24, third round on the CubeXX)
The card reads ~20 MB/s and everybody waits in one queue: what counts is what is
read before Home, in which order, and who else reads meanwhile. Found by writing
marks to /dev/kmsg from `first.c` and with an LD_PRELOAD that logs slow reads.
- `init=/usr/sbin/nuubos-first` (extlinux.conf): it starts Home, then becomes
  init. busybox, five shells and their files used to come first (0.6 s). Static, and
  loaded whole before anything else: a page of it that was missing waited 0.14 s
  behind the reading ahead. Its line in /etc/inittab stays for a start without
  `init=`. Its parent process reports how Home ended: `nuubos-ui-supervisor` runs
  `nuubos-first attach` in place of the first Home.
- Small reads and writes (image mounted, failed-start count, folders) first, then the
  reading ahead, then the scripts and init, once all of it is there.
- The image (`home-image.py`) carries Home's libraries and fontconfig's settings in
  one file, in front of the program: one read in a row. `LD_LIBRARY_PATH` and
  `FONTCONFIG_FILE` are for the first start only; Home forgets them at once.
- fontconfig read the 40 example files of `conf.avail` in every program, 0.2 s:
  `patches/packages/fontconfig/0001`.
- Home does not wait for USERDATA any more (it was 1.7 s): the theme's file and name
  are kept (`theme-<user>`), `warm::reach()` waits only for what lies there (an
  installed theme, an own avatar), covers wait in their threads. `nuubos-themectl`
  (three scripts) is asked after Home is on screen.
- The panel is switched on by the kernel beside the boot (patch 0122), not by the
  first program that draws. Home does not draw a splash nobody sees.
- ext4's `orphan_file` (on by default in new mke2fs) was read at every mount as 128
  single 4 KB reads: ~75 of the root's 80 ms, ~40 of STATE's 50. Patch 0124 reads it
  in one go. Mounting read-only first does not help: it is read there too.
- Result (CubeXX, 6 restarts, kernel time): `init=` at 0.35, all read at 0.80, `main`
  0.87, first live Home on screen 1.71-1.77, so ~3.05 s with the 1.31 before Linux (session
  start: 3.54). Of the 0.85 s in Home: display 0.06, fonts 0.2, window 0.2,
  theme 0.1, first picture 0.25. A start with the console switched off: not timed yet.
- To measure: `/state/ui-trace` = marks in Home's log; `/tmp` helpers are gone, but
  `K()` marks to /dev/kmsg and `CLOCK_BOOTTIME` are all it takes.
- Ideas left: `nuubos-first` without the C library (0.05 s: 800 KB are loaded),
  SPL loading Linux without U-Boot
  (~0.3 s, but the A/B logic is there), fragment 2 of the kernel.

## Does it fit in 128 MB? (PC, real limits, 2026-12-24)
`pc-mem.py`: nuubUI and RetroArch without a GPU in a cgroup, 752x560, cores of
`pc-cores.sh`. "Own" cannot be dropped; files can, but are read again.

| | Own, MB |
|---|---|
| Home | 29 |
| Game (nuubUI + RetroArch): Game Boy Color / NES / PS1 test disc / Mega Drive / GBA 7 MB / SNES 6 MB | 35 / 38 / 43 / 53 / 54 / 56 |
| Our 20 C services, together | 11 |

- Limit 64 MB: Home, the made-up game and PS1 run without reading anything again;
  the large SNES and GBA games are killed. At 72 the SNES one runs but reads 1 GB/s again.
- With 48 MB of swap both run in 56 MB, nothing read again (on the console swap is
  zram, which itself takes a third to a half of what it holds, not counted here): zram is a must there. Without it, 48 MB is too little for any game.
- Room on the Mini, estimated, not measured: 128 - kernel ~15 - our services 11 -
  sound, Wi-Fi, D-Bus, udev ~15 = ~85 MB, less what SigmaStar's drivers reserve.
  So 8 and 16 bit, GBA and PS1 should fit. Not together with a game: Syncthing (~50 MB), Tailscale, ZeroTier.
- x86-64 figures; 32-bit ARM needs a little less. Speed says nothing here.

Tool: `proto/minimal/check-rust.sh MAIN_TREE` type-checks Home and the Quick Menu
on the PC in 3 minutes the first time, without the container (it only runs the
main tree's toolchain, at low priority, with its own copy of the crates).

Missing still: video (mpv) and ports untried.
## Music, ebooks, video without a GPU (PC only, 752x560, 2026-12-24)

`pc-app.sh` runs any Wayland program on nuubUI's screen with no GPU to be seen,
`pc-mem.py MAIN_TREE app MB... -- PROGRAM` does it with a memory limit. Own
memory, x86_64 (armhf pointers are half as large; not measured on ARM):

| | own MB | with nuubUI (its peak at rest, Home: 29) | CPU on the PC |
|---|---|---|---|
| mpv, music (mp3, FLAC) | 23-25 | not limited | 6 ms/s |
| KOReader 2026.07.1, EPUB open | 59 | 89 without a limit; fits in 64 + 48 of compressed swap | 0 at rest |
| mpv, 640x360 / 746x420 / 1280x720 H.264, `wlshm` | 41 / 36 / 70 | 420p: killed at 64, fits in 64 + 48 of swap | 96 / 119 / 321 ms/s |

- Video: the CPU decodes and scales. A Cortex-A7 core is probably 20 times or
  more slower than the PC's (a guess, no Mini Flip here): 720p is out, 360-420p
  is doubtful. The SSD202D has an H.264/H.265 decoder, reachable only with
  SigmaStar's driver and libraries: to be tried on the real console.
- `mediad` without `/dev/dri/renderD128`: `--hwdec=no --vo=wlshm`, and buffers
  of 4 + 1 MiB (music too: mpv would keep up to 200 MB of a stream).
- KOReader: `@ARCH@` in `koreader.app` is arm64 or armhf (portsd). The armhf
  release was only unpacked, not run. Page turns were not timed.
- Music with a game running needs the swap (25 + up to 56 + services 11).
- Found on the way, it would have hit the H700 too: mpv divides its size by the
  screen's scale, which at 1 it learns only from
  `wl_surface.preferred_buffer_scale` (wl_compositor 6). Without that event
  before the first configure it asks for a 0x0 window and dies of a protocol
  error. gamewl.c sends it (test: `screen.sh`, "the scale comes before the size").

## Where we are (2026-12-24, evening): resume here

The branch is merged into `beacon`; nightly 5 is this stack. On the CubeXX: the
new Home (no labwc), kernel #15, light U-Boot, slot b. NOT on it yet, in this order:

1. **Clock that stands still**: `patches/packages/i-slint-core/0004` (cause in
   the patch). Shown on the PC with `package/nuubos/nuubui-home/tests/still-text`
   (3 of 3 wrong before, right after), not built for the console yet. Any text
   that stands still had it, not only the clock. Still to do: a runner so that
   the host tests include it.
2. **Strip between the fade and the bottom bar** (Jingle): `home-bar-y` in
   `home.slint`; right in `ui-shot` at 640x480, 720x480, 720x720, 1280x720.
3. Then one `nuubui-home-rebuild`, install, and look at both on the console: the
   clock must follow the minutes after a start with no button pressed.
4. The white frame when Home arrives: fixed 2026-12-28 (kernel 0135).
5. The merge's RetroArch patch 0020 and emud change are not built here yet:
   `retroarch-rebuild nuubos-emulation-rebuild` (0020 by hand into the build
   folder and `.applied_patches_list`).
6. The device tests of the new stack for nightly 5 have not been started: MIN-1..4,
   games, ports, keyboard, video, streaming, HDMI, casting, user picker, labwc
   fallback. `screen.sh` can fail when many tests run beside it; alone it passes.
7. Close `minimal-stack`: its worktree holds the build output in use, decide
   first where to build from.

Seen by the maintainer while playing on the CubeXX (2026-12-24, evening), to fix
for nightly 5. Causes below are read from the code, not checked yet:

1. **HDMI plugged in with a game open: the game freezes until the cable is out**,
   then goes on. Fixed 2026-12-25: not the display but the sound, see audio.md
   ("A stream moved to another sink"). Test AUD-3. To be seen with a real TV.
2. **RetroArch's notifications are huge.** Fixed 2026-12-25: `wl_output` said
   0x0 mm, RetroArch divided by it and fell back to scale 1.0; with the panel's
   real size (`screen_mm()`, 71x71 on the CubeXX) it is 0.59, as on labwc.
3. **The volume bar goes on for ~1 s after the button is let go.** Suspect: every
   key repeat is one `VOLUME KEY`, and `audiod` rewrites `nuubos.conf` with an
   fsync at each step (`update_config`), so the repeats queue up. Idea: apply at
   once, save once when the button is let go, drop repeats that are waiting.
   Fixed 2026-12-25; the idea was wrong (audiod already saves once, 400 ms after
   the last step). The menu drew the bar at every repeat, slower than they come.
   Waiting steps are now taken together: 0.00 s after the release.

After the evening of play (2026-12-25), also for nightly 5:

4. **Many games do not start or are very slow.** Cause found 2026-12-25: `gamewl.c`
   looked for the GPU once, at its start. Home now starts at 0.4 s, the GPU's
   driver at 2.0 s: "no GPU" for the whole session, linux-dmabuf offered as
   version 3, which names no GPU, and **EGL failed in every program**. OpenGL
   games drew by CPU (3DS at 24 %) or fell back to Vulkan or ended (PPSSPP);
   Vulkan ones were fine. Now asked when a client connects. Checks: MIN-1
   (version 4), EMU-10 ("drawing with OpenGL ES"). **Rule: a program that starts
   with Home must not take a driver's absence at its start as an answer.**
   Trap when measuring: 3DS games run in portsd, emud says `idle` meanwhile.
   CubeXX, QA, before -> after: Mario Kart 7 24 % -> 100 %; Need for Speed (PSP)
   ended by itself -> 60 fps. One game of each of 29 systems: all start; all at
   full speed but Amiga 1200 games: 30 fps, 38 with three swap chain images (now
   for every game that needs the full clock). PUAE is too slow there (A500: 50):
   puae2021 to be tried.
   Traps: a restart makes the default user active again, not QA: activate and
   check it before a launch.
5. **The graphics stack for games (Mesa, the GPU driver, RetroArch's libraries) is
   to be loaded in the background once Home is on screen**, so that the first
   game does not pay for it.
   Done (`warm-games.sh`, 4 s after the boot; file cache only, 73 MB, not under
   400 MB of RAM): first picture 2.6 -> 1.75 s with an empty cache. The
   rest of the first launch (3.0 s, the second 1.0) was emud waiting 1.5 s for
   the offline achievements proxy (Python). It now opens the port itself and
   hands it over (`RAOFFLINEPROXY_LISTEN_FD`): the game starts at once, its
   login waits in the queue. No proxy running before it is needed: RAM.

Order decided by the maintainer: first finish the boot (2 s), then all of these.

## On for everyone (user, 2026-12-25)
From nightly 5 the minimal stack and Fast Startup are on by default ("è una nightly quindi si sperimenta"). Off: `nuubos-ui-direct off` (writes `/state/ui-labwc`; the old `/state/ui-direct` means nothing now), the Fast Startup switch (`FAST_START=0`). labwc stays as the net: safe mode, two failed starts in a row.

## Boot time limit (user, 2026-12-25)
Power button to Home in at most **2.5 s**, on every change from here on. It is a
limit, not a target to beat: once the current round is in, stability of the new
stack comes before another 0.1 s.

## Less RAM, CPU and GPU, idle and in use (user, 2026-12-25; after the bug fixes)
For the Mini Flip (~128 MB), and for battery and speed on the others. **No function
is lost**: what is not in use is not running, and starts when it is asked for.
CubeXX on Home, nobody touching it, 20 s, before any of this work:

| | |
|---|---|
| RAM used | 215 of 987 MB (sum of the programs' PSS 222, with the 10 of the measuring one) |
| nuubui-home / syncthing / wireplumber + pipewire | 76 / 65 / 30 MB |
| all the others together | ~40 MB |
| CPU | 0.3 % of 4 cores, but ~1340 context switches and ~1230 interrupts a second |

Not only idle: also during a game, a video, a book, streaming, for the part that is
ours (Home behind the game, daemons, how the picture gets to the display, sound,
overlays, logs), measured against the emulator alone. The baseline of these is still
to be taken: RAM and CPU of everything that is not the emulator, frames copied or
composed, wake-ups, battery current.

To look at: who wakes the CPU 1200 times a second (frequency governor thread,
Wi-Fi's SDIO thread first); GPU clock at 432 MHz with nothing on it, is it off?

## 2.2 s: the round of 2026-12-25 (CubeXX, restarts, Fast Startup)
| | Before Linux | Linux to the first picture | Total |
|---|---|---|---|
| Morning | 1.31 | 1.71 | 3.0 |
| End | 0.76 | 1.45 | 2.2 |

"Home shown" in the traces is 0.1 s before the picture is on the display ("first
frame"); `/run/nuubos/home-shown` and BOOT-7 have the second. From power off the
boot ROM adds 0.32 s (`spl_dram_start_s` 0.36 instead of 0.04, measured 2026-12-26):
1.09 + 1.45 = **2.54 s, 0.04 over the limit**; BOOT-7 fails after a start from off and
passes after a restart (2.2 s). To be won in U-Boot (0.66 s after the DRAM), with
somebody next to the console. The first start after new files of Home: 0.7 s more, once.

- **SPL 0.61 -> 0.13 s** (U-Boot patches 0017, 0018): data cache and MMU while U-Boot
  is loaded, the known DRAM set-up checked on 4 KiB, the card not started twice.
  Checked: restarts, full training (5.9 s before Linux), sleep. Only on the CubeXX.
- **EROFS in place of squashfs + loop**: the loop device serves one request at a time;
  what was there waited behind what was still coming. Mounted from the file with
  `directio`; its own readahead unpacks on all cores.
- **Order of the reads**: ld.so, fonts, the program's first block and pointer tables,
  libraries (only the blocks a start touches), then the rest. `strace` does not show
  this; a sampler of `/proc/PID/stack` every 4 ms from `nuubos-first` does.
- One block of inodes at a time until Home is there (`inode_readahead_blks`).
- Kernel `linux-small-2.fragment` in use: 8.6 -> 7.6 MB packed.

Tried and dropped:
- `wait_for_root()` waiting for the root device alone: **the console does not start**.
- A 1 ms power-on delay of the card, the power chip's bus at 200 kHz: taken out with it,
  never tried alone. 20-40 ms, not worth it.
- D-cache in U-Boot proper before relocation: hangs (60 ms).
- nuubUI for size (`opt-level = "s"`): not smaller, 0.3 s slower.
- Reading ahead at idle priority: slower, it holds locks others need. Requests of
  256 KB at most, `rodata=noalias`: nothing.
- Some trial starts showed the first picture 1 s late (2.4 s); not seen in 5 of 5
  with the final parts, cause not found. BOOT-7 would tell.

**A kernel on trial without taking the card out**: the slot mechanism of the updates.
Kernel and device trees in `/boot/trial` of the spare slot, its extlinux.conf with
`root=/dev/mmcblk0p5` and `rootwait=15`, `nuubos-slot.cfg` with `nuubos_try=a`,
`nuubos_tries=1`: one start; whatever goes wrong, the next one is the good slot.

**A patch changed or taken back does not change the build tree** (`linux-rebuild` does
not patch again): the colour table taken back on 24 Dec was still in there and came
back on the display. Before a kernel goes on a console, compare the tree with a clean
unpack + all patches, for every file they touch.
- GPU fault and a console that went down (CubeXX, 2026-12-25 22:07; looked into 2026-12-26). panfrost's `dump_core` (on by default) copies all the memory of the first failed job to RAM for a debugger: with 1 GB and little free, off now (`etc/modprobe.d/panfrost.conf`, BOOT-2). The port "A Meta Data Game" (Godot 3.5) gives one `gpu sched timeout` on js=0 at EVERY start, memory free or not, with every PAN_MESA_DEBUG setting: one drawing longer than the kernel's 500 ms, stopped by it; the game goes on, and with the dump off so does everything else. It is not a sign of low memory, as first thought: purging the caches 4-5 times a second (`echo 2 > drop_caches`) gives no fault in RetroArch (GL, Vulkan), PPSSPP or ports once started. The JOB_BUS_FAULT of the 25th itself was not seen again; its cause is open.
- Whose pace (gamewl.c `waits_for_us`, 2026-12-26): the 30 fps cadence is for clients that do not wait for our frame callback. SDL3 asks for one all the time without waiting (again as soon as it got the last), so PPSSPP 2.0.2 was taken for RetroArch and lost its cadence (GTA: pictures of 1 and 3 refreshes). One that waits asks together with its picture (within 3 ms); a majority of the last pictures decides.
- A CPU-drawn window takes the screen when its picture comes, not once drawn: with one picture only, come while another window's was on its way, it was never shown (found by a test that failed one run in ten, 2026-12-26).
- The first seconds: Home is there about 3 s before the services. What a user chooses meanwhile must not be lost: Restart and Power Off wait for `systemd.sock` (20 s, then `/sbin/reboot`), the Quick Menu takes its language from Home when localizationd does not answer yet (it was English; both reported by the user, 2026-12-26). Test PWR-7.

## A new card and KOReader (2026-12-27, first test of the nightly 5 image)
- An empty Home for ~30 s before the initial setup: with nothing kept and usersd not
  up yet (the first start makes the partitions), Home was shown 1.5 s after its own
  start. It now waits for the users (`home_deadline`, main.rs); the splash stays.
- "Which button confirms?" went back to the language with the D-pad's Up or Left,
  which is what one presses in front of two cards side by side. Now Select, as its
  hint says; the D-pad marks a card and either button takes it, or the button wanted
  is pressed right away (`oob_swaps`). Test: `nuubui-home/tests/start.sh`.
- KOReader ignored every button: SDL gives the gamepad only to a window with the
  keyboard focus, and the seat announced a keyboard only with one attached.
  `gameinput.c` always announces it. Tests: `tests/screen.sh`, PORT-3.
- The short green flash at the start of the CubeXX: fixed 2026-12-28 (open-items.md).

## Left on labwc by charging (2027-01-02, user's CubeXX on 1.1.0-rc.3+)

- Seen as "the start has become slow" with Fast Startup on: labwc was running, `/state/recovery/ui-direct-tries` was 2. `nuubos-first` counted the start (`prepare_home`) before asking whether the charger had switched the console on, so each charge from off left a failed start behind; the second one meant labwc for good. In 1.1.0-rc.1 to rc.3.
- Now the charger is asked first (`only_charging`, host test `first.sh`), and an update that is kept clears the count (`nuubos-update-apply confirm`, `update.sh`), which also frees the consoles already left there. By hand: `nuubos-ui-direct on`.
- First thing to look at for a slow start: `nuubos-ui-direct status` (`tries=2`) and `pidof labwc`.
