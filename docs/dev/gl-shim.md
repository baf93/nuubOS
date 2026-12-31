# Desktop GL -> GLES thin shim (`libgl_nuubos_shim.so`)

Origin: PR #57 by buffgwen (2026-11-25..27, spec "thin shim GL nuubOS v2.1",
Spanish, kept in that PR), integrated into 1.1 "Beacon" on 2026-12-04 with our
packaging (aarch64 in the image, armhf in the downloadable 32-bit runtime).
Package `package/nuubos/gl-nuubos-shim`, source `src/nuubos_gl_shim.c`
(GPL-3.0-or-later, ~7.7k lines, builds without warnings at `-Wall -Wextra`).

## What it does
PortMaster ports written for desktop OpenGL (MonoGame/FNA through MojoShader,
GL 1.x/2.1 fixed function, GLSL 1.10/1.20) on a GPU that only has Mesa GLES 3.1
(Panfrost, Mali-G31). Preloaded into port game sessions, it intercepts GL/EGL
entry points and `dlopen`/`dlsym`. The GL work is active only in `mono*`
processes or with `MONOGAME_PATCH` (native GLES ports stay untouched); the
`RTLD_DEEPBIND` load protects Mesa's libLLVM from mono-sgen's static LLVM. It:
- A: identity strings, advertised versions/extensions (with every advertised
  ARB/EXT alias resolvable by `shim_lookup_gl`).
- B: double -> float at the API boundary and in uniforms.
- C: default framebuffer / draw-buffer emulation.
- D: `glMapBuffer` -> `glMapBufferRange`.
- E: 1D textures, BGRA swizzle (CPU by default, `NUUBOS_SHIM_BGRA_MODE=ext`
  opt-in), `glGetTexImage` by FBO readback (RGBA8 level 0, 2D: the invisible
  Stardew Valley farmer), CPU DXT decode as fallback only (Panfrost has S3TC).
- F/G.2/H: legacy primitives (quads -> indexed triangles), immediate mode,
  matrix stacks, fixed-function state through a `ShimFF` UBO
  (`sizeof == 3808`, `_Static_assert`), GLSL 1.20 -> ES 300/310 rewrite,
  push/pop attrib, alpha test, texenv, display lists (nesting <= 64).
- G.3 (opt-in, `NUUBOS_SHIM_GEOM_EMU=1` / `NUUBOS_SHIM_TESS_EMU=1`): a closed
  subset of geometry/tessellation emulation. Decision: not extended (no real
  port needs it); unsupported cases are traced and not drawn.
- gl4es redirect: PortMaster's bundled gl4es `libGL.so.1` is `dlopen`ed as
  Mesa `libGLESv2.so.2` (gl4es on desktop GL drew a black window on nuubOS),
  whatever `NUUBOS_SHIM_DESKTOP_GL` says (0 = no desktop identity, 1 = force,
  unset = automatic). It also replaces the old Mono `mono-gl-fix` preload.
- `/usr/lib/libGL.so.1` -> the shim: a `DT_NEEDED libGL.so.1` without its own
  gl4es gets the desktop entry points. No GLX. Nothing else in the image uses
  libGL.
Debug: `NUUBOS_SHIM_DEBUG=1` (stderr, bounded traces; never left on).

## Integration (nuubos-ports)
- portsd sets `BASH_ENV=/usr/lib/nuubos/ports/bash-env.sh` for game sessions
  (not `PortMaster.sh`). It adds the preload once (bare SONAME: each ABI's
  ld.so finds its own copy), makes `EGL_PLATFORM` and `SDL_RENDER_DRIVER`
  readonly without a value (PortMaster launchers export
  `EGL_PLATFORM=surfaceless` / `SDL_RENDER_DRIVER=opengles2` after
  `mod_nuubOS.txt`; a readonly name makes those late exports fail and the
  child never sees them) and pins `SDL3SHIM_SDL2_VIDEODRIVER=wayland` for the
  SDL3 -> SDL2 shim.
- Lesson of the 2026-11-26 regression (Stardew Valley not starting, a
  black screen in another port, a slow 3DS emulator port): `bash-env.sh` had
  also made `SDL_VIDEODRIVER` readonly (it clashed with `mod_nuubOS.txt`,
  "readonly variable") and set Wayland scaling hints and
  `force_s3tc_enable`. Keep `bash-env.sh` to the three items above; never
  make a variable readonly that `mod_nuubOS.txt` or a launcher must set.
- The shim calls `setenv("force_s3tc_enable", "true", 0)` (never overwrite:
  spec decision, confirmed by buffgwen's tests).
- A port script with `set -e` that exports `EGL_PLATFORM` or
  `SDL_RENDER_DRIVER` stops at that line: none seen so far; check this
  first when a port exits right after start.

## Known limitations (accepted)
- Stardew Valley: visual glitches on the loading screen and in the first bus
  scene (partial sky, a flat grey area, a striped layer). Not caused by the
  shim: A/B without gl4es, without the `glGetTexImage` hook, with mipmaps off,
  BGRA ext, clamp-to-edge and highp all identical.
- No geometry/tessellation beyond the G.3 subset; no `glBindFragDataLocation`,
  `glTexGen`, point parameters or double vertex attributes.

## Bugs fixed during the PR work (for whoever touches the code)
`glCompressedTexImage2D` with `data == NULL` (storage only) crashed in the DXT
decoder; quads: index capacity counted in indices vs bytes, a dangling scratch
pointer after `realloc`, in-place widening over unread input indices;
`glTexParameter{i,f}v` treated every pname as a vector (only
`GL_TEXTURE_BORDER_COLOR` is); the BGRA swizzle reset the unpack state before
reading it; `GL_GENERATE_MIPMAP` never ran (`ff_has_mipmap_id(0)`);
`ensure_scratch_key` raced between threads (now `pthread_once`).

## Unbound block (2026-12-29, Shovel Knight on Reddit)
Translated shaders read legacy state from the `ShimFF` UBO. It was created at
the first `glUseProgram` or the first draw after a state change, and its binding
point (`max_ubo_bindings - 1`) was known only then:
- programs linked before that kept point 0, where nothing is bound. Only those
  with a legacy attribute were put right in `glUseProgram`: a game that links all
  its shaders while it loads drew from address 0;
- a program that draws with every state at its default (`glBegin` alone) never
  got a UBO at all (`ff_sync` returned on "not dirty").

On Panfrost: `Unhandled Page fault ... JOB_BUS_FAULT`, then `gpu sched timeout`,
500 ms a frame (4 fps). Now `ff_sync` creates it whenever it is missing, and
`glLinkProgram` asks for it. The internal glBegin program declared a 14 KB block
over the 3.8 KB buffer (undefined): only the matrix now. Limits asked at the start
on a context below ES 3.1 left GL_INVALID_ENUM for the game: cleared. In 32 and
64 bit alike. Test PORT-5 (`tests/qa/device/qa-gl.c`).

How to look at an x86 port without the game (box86, gl4es redirect): a small i386
SDL2 + GL program (`gcc -m32` in an ubuntu:22.04 container) under the game's file
name. Checked that way with Shovel Knight's own launcher: 4 -> 60 fps, picture
right. The real game was not at hand.

## doukutsu-rs (2026-12-12, WhatPriceLJN's black screen on 1.0.0)
- 1.0.0 (no shim): the launcher points SDL at the bundled gl4es, whose desktop
  GL path draws black on nuubOS (sound and input work).
- Nightly 1: stack overflow at start. Found with a temporary SIGSEGV backtrace
  preload (the sandbox cannot dump core: exFAT, `suid_dumpable=0`, user
  namespace): gl4es's `eglGetPlatformDisplayEXT` called itself. PortMaster's
  `libgl_default.txt` puts `$GAMEDIR/gl4es.aarch64` first in
  `LD_LIBRARY_PATH`, so the shim's redirect of gl4es's libEGL to the bare
  "libEGL.so.1" found gl4es's libEGL again. Fix: `mesa_path()`, the redirected
  `libEGL.so.1` / `libGLESv2.so.2` (and `ensure_gl_ptrs`) open the copy next
  to the shim (each ABI's Mesa sits beside its shim). Hardening in the same
  change: `real_sym()` never keeps one of the shim's own exports as a "real"
  pointer (dlsym on RTLD_DEFAULT or the program handle finds the preloaded
  aliases first).
- After that it ran but drew black in the shim's desktop GL mode (switched on
  by the gl4es libGL request; shaders translate without errors, cause not
  found yet). doukutsu-rs renders on GLES by itself, so `bash-env.sh` sets
  `NUUBOS_SHIM_DESKTOP_GL=0` for launchers named `doukutsu*`. Open: why
  desktop mode draws nothing for it (a per-feature bisect of mode C/G.2).
- QA PORT-1 checks both (a fake gl4es libEGL in `LD_LIBRARY_PATH`, the quirk).

## GLX (2026-12-13, X11 ports with 3D)
nuubOS has no GLX (Mesa is built without X11). `nuubos_glx.c`, included at the end of `nuubos_gl_shim.c`, gives X11 ports the GLX 1.4 API on top of the shim. Of the 90 X11 ports in the catalogue 31 link libGL, but only 3 really call GLX on aarch64 (Search and Rescue II = Xlib + GLX, The Secret Chronicles and Open Hexagon = SFML); all three are linked BIND_NOW, so every GL symbol they import must resolve at load.
- A GLX context is a GLES 3 context of the system Mesa on the EGL surfaceless platform (`EGL_PLATFORM_SURFACELESS_MESA`), created through `shim_eglCreateContext` (desktop mode, so the shim's GL 1.x layer applies). A drawable is an EGL pbuffer of the window's size (recreated when XGetGeometry changes).
- `glXSwapBuffers`: glReadPixels, RGBA -> BGRX with a vertical flip, XPutImage, XFlush; paced at 60 Hz x swap interval. Software copy, fine for the 2D/light 3D these ports draw (SaR2 at ~21 % CPU on the CubeXX).
- Xlib functions are resolved at run time from the port's own libX11 (`dlopen("libX11.so.6", RTLD_NOLOAD)`, then RTLD_DEFAULT): a library loaded RTLD_LOCAL (Python ctypes in PORT-1) is invisible to RTLD_DEFAULT.
- `libGL.so.1` is no longer a symlink to the shim but a code-less library (soname libGL.so.1, NEEDED shim + libGLESv2 + libEGL), so a BIND_NOW port finds GLES entry points through it.
- Legacy GL the ports use: glRasterPos2f/2i/3f, glWindowPos2i and glBitmap are real (bitmap -> alpha texture, window-space quad in the raster colour with a private program, GL state restored); glRectf/i via glBegin; selection (glRenderMode/names), glPixelZoom, glLineStipple, client attrib stack are no-ops.
- glvnd's split `libGLX.so.0` / `libOpenGL.so.0` (Ubuntu-built ports, the compat libGLU and Qt6OpenGL) are code-less libraries like libGL.so.1 (2026-12-17): the compat set had jammy's glvnd (libglx0, libopengl0, libglvnd0), which dispatched to a vendor `libGLX_mesa` nuubOS does not have. lock.sh skips sonames the system has, so the compat set no longer takes them (files.txt, debs.mk, hashes updated by hand the same way). On a device updated by deploy instead of an image: remove the six glvnd files from `/usr/lib/nuubos/ports-compat` and `/run/nuubos/ports-ld.so.cache`. Pixmaps are stubs.
- RetroArch cores: libGL.so.1 / libGLX.so.0 / libOpenGL.so.0 / the shim count as missing in `core-check.h` (`core_ports_only_library`): RetroArch has no desktop GL context, a core that needs one still cannot run.
- QA: PORT-1 runs a ctypes GLX probe in the sandbox (red clear -> XGetPixel = ff0000), through libGL.so.1 and through libGLX.so.0 + libOpenGL.so.0.

## Status in Beacon (2026-12-04)
- aarch64 build in the image (`BR2_PACKAGE_GL_NUUBOS_SHIM`, selected by
  nuubos-ports); armhf build: in the downloadable 32-bit runtime
  (ports-armhf.md).
- buffgwen validated it with Mesa 26.2.7 (PR #54); Beacon still has Mesa
  25.0.6: re-check the MonoGame ports on it before 1.1.

## Libraries loaded for themselves only (2026-12-25)
- Python loads its modules with `RTLD_LOCAL`, and with them their libSDL2: `dlsym(RTLD_NEXT, "SDL_GL_GetProcAddress")` found nothing, and every GL function the shim does not wrap was "not loaded" (Pyxel ports; Megaball ended at `glUniform2f`). `next_sym()` then asks the library already in memory (`RTLD_NOLOAD`: libSDL2, libSDL3, libEGL).
- Pyxel asks for desktop GL 2.1 first and takes GLES if refused; through the shim the picture stayed black. `bash-env.sh` sets `NUUBOS_SHIM_DESKTOP_GL=0` for launchers with `runtime="pyxel_...`. Tests PORT-1 (`sdl_local`, `pyxel_quirk`) and PORT-3.

## LOVE games and a variable called "texture" (Balatro, 2026-12-31)
Reddit, RG40XX H, rc.1: "Cannot compile vertex shader code ... no matching function for call to `texture(sampler2D, vec2)'". Reproduced on the CubeXX with a small LOVE 11.5 game. LOVE asks for desktop OpenGL first and got the shim's; before GLSL 1.30 `texture` is a free name, and the `effect(vec4 color, Image texture, ...)` of most LOVE shaders uses it; the shim makes ES 3.00 of them, where `texture()` is the function behind `texture2D`/`Texel` and the parameter hides it.
- Shim: in sources older than 1.30 a `texture` that is not called becomes `shim_var_texture`; `glGetUniformLocation` and `glGetActiveUniform` keep the game's name. Not in a vertex shader with an attribute of that name.
- portsd: `LOVE_GRAPHICS_USE_OPENGLES=1`, so LOVE takes the GPU's own OpenGL ES, as on the other systems its ports are made for. Both ways checked.
- QA PORT-5, mode `t` (64 bit). The 32-bit shim is in the downloadable 32-bit runtime: it needs a new one (then `t32` in PORT-5).
