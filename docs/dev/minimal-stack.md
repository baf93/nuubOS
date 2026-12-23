# Minimal stack (prototype, branch `minimal-stack`)

Goal (the user, 2026-12-23): one UI and one architecture for every console, the
Mini included, with today's functions. What counts: the time until Home is
**visible** and the **RAM** used. As much as possible comes from caches.

## Design

- nuubUI (the same Slint UI and theme engine) draws by CPU straight to KMS
  (`nuubui-home/src/src/kmsui.rs`, `NUUBOS_UI_OUTPUT=kms`): no compositor, EGL
  or Mesa. Input already comes from inputd, not from Wayland.
- Small compositor of our own (the user's idea), not a general one: the game or
  Home below, ONE full-screen transparent layer above, on which menu, stream HUD
  and notifications are composed together (`nuubos-quick-menu/src/src/kms.rs`).
  Works today with the Quick Menu as its own process: it takes nuubUI's DRM
  descriptor with `pidfd_getfd` (one open file, one DRM master). Page flip
  events belong to the open file, so the Quick Menu must never ask for them.
- Games: `proto/minimal/gamewl.c`, a Wayland server for ONE full-screen client
  (xdg_shell, linux-dmabuf v4, wl_output, an empty seat). Its buffers go
  straight on the primary plane, never composed. RetroArch and PPSSPP run
  unchanged, Vulkan and OpenGL. A buffer is flipped as soon as it is committed
  and the frame callback goes out when it is on screen; the end of a flip comes
  from an OUT_FENCE, not from an event. nuubUI lends the screen over
  `/run/nuubos/kms-lend` (one byte = its last flip is done; hanging up gives it
  back, also after a crash) and draws nothing meanwhile. Prototype in C, to be
  merged into nuubUI's process with one atomic commit for game and menu.
- To do: Home and Quick Menu in one process, for the RAM.
- Boot: last Home picture -> Home from cached service data -> live data.

## Caches

Rule: caches live on the card, not in RAM, and each has a key that makes it
invalid by itself (content, version or stamp). A cache that is missing, old or
broken only costs time, never a wrong or failed start.

| What | State |
|---|---|
| Last Home picture (`home.qoi`, saved at shutdown, shown by `first.c`) | works |
| Last block of libraryd, usersd, regionald, localizationd (`warm.rs`) | works |
| Cover pack | already in the product |
| nuubUI compressed, 24 -> 8.2 MB, unpacked in 0.37 s | works; EROFS would do it without the RAM copy |
| Fonts (index, shaped glyphs), decoded avatar and icons, theme for this panel | idea, measure first |

Rules for the picture and the cached user: never the Home of a user who still
has to be chosen (more than one user and login mode `select`); no old clock or
battery in it (to do: today the picture holds them).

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
- `/dev/random` is ready only at ~1.8 s and nuubUI's hash maps wait for it:
  the saved seed has to be loaded first.
- Kernel, still to cut: Wi-Fi SDIO probe 150 ms, framebuffer console 60-80 ms.
- Planes: three can be used on the panel's CRTC; a translucent ARGB overlay
  over the primary works (`proto/minimal/planes.c`, plane state checked, not
  yet looked at on the panel).
- RAM (PSS): product Home 122 MB + Quick Menu 72 + labwc 38 = ~231; prototype
  Home 84-87 + Quick Menu 31 = ~118. Goal: 40-50 in all.
- Large redraws take 30-45 ms (~25-30 fps): to be made faster.

## The overlay plane on DE33

Only the layer's *address* waits for the vblank; enable, disable, size and
position act at once, in the middle of the picture. Turning the plane on and off
with the menu flashed at random, always in the lower part (below the beam). With
the layer always on, transparent when empty, the flashes are gone (user's check,
CubeXX, 2026-12-23). `NUUBOS_OVERLAY_OFF=1` brings back the off-when-empty way.
To do: enable and disable in the kernel right after a vblank, so an empty layer
can go off; what the always-on layer costs in power and bandwidth is not measured.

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

An indication, not a benchmark: `early.sh` sets the performance governor, and
the clocks were not recorded. Single dropped frames (33 ms) happen now and then,
more with the menu in use; commit to screen is 5-14 ms. Press to picture is not
measured (`tools/latency`).

## Not tested yet

Ports, streaming, video and browser (subsurfaces, shared memory, keyboard and
pointer are missing in gamewl), the on-screen keyboard, screen casting and night
light (labwc protocols), HyperSleep during a game, HDMI, the rotated RG28XX,
user picker, updates, panels other than 720x720, a crash of the game or of
gamewl.

## Prototype traps

- `/run/nuubos/ui-control` is made by `nuubui-home-session` in the product;
  without it Home's picture is not saved at shutdown.

- The process must be called `nuubui-home`: the shutdown stops it by name, and
  otherwise USERDATA stays busy and is left dirty.
- `early.sh` mounts USERDATA without the product's check; a real version must
  keep it.
- Tools: `proto/minimal/` (`build-home.sh`, `early.sh` = one test boot that
  restores the normal inittab first, `build-gamewl.sh`, `shot.c`, `shotplanes.c`, `planes.c`, `floor.c`).
