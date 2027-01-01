# libretro packages (EPIC-013)

RetroArch is the nuubOS emulation backend; `nuubos-emud`
(`package/nuubos/nuubos-emulation`) owns game sessions. These packages build
RetroArch and the default core matrix for Allwinner H700 (Cortex-A53 4x1.5 GHz,
Mali-G31 MP2 on Mesa Panfrost, GLES only).

## Default core matrix

The order in `nuubos-emulation/src/cores.conf` decides which core a system
uses (bundled cores first, then cores downloaded from RetroArch Advanced into
`/userdata/retroarch/cores`). Systems marked *partial* run only part of their
library at full speed on H700. *BIOS* means the user must provide the
console's own firmware in `/userdata/bios` (not redistributable); without it
the game does not start.

| Systems (folders) | Core | Licence | Notes |
|---|---|---|---|
| NES, FDS | FCEUmm | GPL-2.0+ | FDS: BIOS `disksys.rom` |
| NES, FDS (second core, nightly 3) | Nestopia UE | GPL-2.0+ | a Core choice in Game/System Settings; FDS: BIOS `disksys.rom` |
| NES, FDS (third core, nightly 5) | arqNES | GPL-2.0 (parts MIT) | a Core choice; FDS: BIOS `disksys.rom` |
| SNES, Satellaview, Sufami Turbo | Snes9x | **non-commercial** | BS-X / Sufami: BIOS |
| Game Boy / Color | Gambatte | GPL-2.0 | |
| Game Boy Advance | mGBA | MPL-2.0 | |
| Game Boy / Color, Game Boy Advance (second core, nightly 5) | arqGBA | GPL-2.0 (parts MPL-2.0, MIT) | a Core choice; ARM64 recompiler, its own free BIOS built in |
| Nintendo 64 | ParaLLEl N64 (`parallel_n64`: upstream source, built for GLES with gln64 at 320x240; no GLideN64, no Vulkan; the buildbot build crashes with GLES and is not offered) | GPL-2.0 | full speed on the CubeXX for every tested title; Yoshi's Story draws wrong with gln64 (switch the game to Mupen64Plus-Next) |
| Nintendo 64 (alternative, per game) | Mupen64Plus-Next-nuubOS (`mupen64plus_next_nuubos`: GLES3 GLideN64, 320x240, extra 400x300/480x360 options; upstream downloadable) | GPL-2.0 | more accurate, slower on Mali-G31 (F-Zero X, Doom 64, MK4 below full speed); libdragon IPL3 (2023+) homebrew does not boot |
| Nintendo DS | melonDS-nuubOS (`melonds_nuubos`: melonDS DS on melonDS 1.x + nuubOS H700 patches, ARM64 JIT, stylus mode and screen layouts on hotkeys; package libretro-melondsds since nightly 3; upstream melonDS and melonDS DS downloadable) | GPL-3.0 | partial |
| Virtual Boy | Beetle VB | GPL-2.0 | |
| Pokémon Mini | PokeMini | GPL-3.0 | free BIOS built in |
| SG-1000, Master System, Game Gear, Mega Drive, Mega-CD | Genesis Plus GX | **non-commercial** | Mega-CD: BIOS |
| 32X | PicoDrive | **non-commercial** | |
| Saturn | YabaSanshiro-nuubOS (`yabasanshiro_nuubos`: YabaSanshiro A53/GLES3 profile + nuubOS Panfrost patches; upstream YabaSanshiro downloadable) | GPL-2.0 | partial; BIOS `saturn_bios.bin` (the core refuses to start without one, even with HLE forced) |
| Dreamcast, NAOMI, Atomiswave | Flycast 2.7 standalone (`flycast_standalone`, `package/emulators/flycast-standalone`: the RK3326 patches of github.com/lcdyk0517/3326_cores_builds + nuubOS's control) by default; Flycast-nuubOS (`flycast_nuubos`: Flycast A53/GLES profile + nuubOS Panfrost and threaded-rendering patches; no upstream alternative: the aarch64 buildbot Flycast wants desktop OpenGL and libgomp) | GPL-2.0 | partial; NAOMI/Atomiswave: BIOS |
| PlayStation | PCSX ReARMed | GPL-2.0 | HLE BIOS |
| PSP | PPSSPP-nuubOS (`ppsspp_nuubos`: PPSSPP 2.0.2 + nuubOS Panfrost patches + the display list thread of github.com/lcdyk0517/3326_cores_builds; upstream PPSSPP downloadable) | GPL-2.0+ | partial; assets shipped; patched to avoid GPU waits on Panfrost (docs/dev/emulation.md) |
| PC Engine / CD | Beetle PCE Fast | GPL-2.0 | CD: BIOS `syscard3.pce` |
| Arcade, FBNeo, CPS-1/2/3, Neo Geo | FinalBurn Neo | **non-commercial** | Neo Geo: `neogeo.zip` |
| Neo Geo (Geolith) | Geolith | BSD-3-Clause | BIOS |
| Neo Geo CD | NeoCD | LGPL-3.0 | BIOS |
| MAME | MAME 2003-Plus (0.78 sets) | **non-commercial** | |
| Neo Geo Pocket / Color | Beetle NeoPop | GPL-2.0 | |
| WonderSwan / Color | Beetle Cygne | GPL-2.0 | |
| Lynx | Handy | Zlib | |
| Atari 2600 | Stella 2014 | GPL-2.0 | |
| Atari 5200 | a5200 | GPL-2.0 | BIOS `5200.rom` |
| Atari 7800 | ProSystem | GPL-2.0 | |
| Atari 800 / XE | Atari800 | GPL-2.0 | free Altirra OS built in |
| Atari ST | Hatari + EmuTOS | GPL-2.0+ | EmuTOS shipped as `tos.img` |
| Channel F | FreeChaF | GPL-3.0 | BIOS |
| ColecoVision | Gearcoleco | GPL-3.0 | BIOS `colecovision.rom` |
| Intellivision | FreeIntv | GPL-3.0 | BIOS `exec.bin`, `grom.bin` |
| Odyssey² | O2EM | Artistic-2.0 | BIOS `o2rom.bin` |
| Supervision | Potator | Unlicense | |
| Mega Duck | SameDuck | MIT | |
| Vectrex | vecx (software renderer) | GPL-3.0 | built-in system ROM |
| C64, C128, Plus/4, VIC-20 | VICE x64 / x128 / xplus4 / xvic | GPL-2.0 | BIOS: Commodore ROMs in `vice/<machine>/` and `vice/DRIVES/` (bios.conf), see below |
| Amiga | PUAE | GPL-2.0 | AROS Kickstart replacement built in (boots, but most floppy games need the real Kickstart `kick34005.A500` / `kick40068.A1200`) |
| Amstrad CPC | Caprice32 | GPL-2.0 | Amstrad ROMs embedded (redistribution permitted by Amstrad) |
| ZX Spectrum | Fuse | GPL-3.0 | Amstrad ROMs embedded (permitted) |
| SAM Coupé | SimCoupé | GPL-2.0 | ROM embedded (permitted); patched to insert the loaded disk |
| MSX / MSX2 / MSX2+ | blueMSX + C-BIOS | GPL-2.0, C-BIOS BSD | only C-BIOS machines shipped |
| Macintosh | Mini vMac | GPL-2.0 | BIOS `MacII.ROM` / `vMac.ROM` |
| PC-88 | QUASI88 | BSD-3-Clause | BIOS |
| PC-98 | Neko Project II kai | MIT | BIOS |
| Sharp X1 | X Millennium | BSD-3-Clause | BIOS |
| Sharp X68000 | PX68K | GPL-2.0 | BIOS |
| Palm OS | Mu | **CC BY-NC 3.0** | BIOS `palmos41-en-m515.rom` |
| MS-DOS | DOSBox Pure | GPL-2.0 | |
| ScummVM | ScummVM (lite engine set) | GPL-3.0+ | engine data and themes shipped |
| PICO-8 | FAKE-08-nuubOS (`fake08_nuubos`: FAKE-08 with its Lua interpreter optimized; upstream FAKE-08 downloadable) | MIT | a user's own `pico8_64` + `pico8.dat` in `/userdata/bios/pico-8` enables native PICO-8 (`pico8_native`, preferred; no states/cheats/netplay/RetroAchievements) |
| PICO-8 (alternative, per game) | Retro8 | GPL-3.0 | no savestates; some Lua quirks and fixed-point arithmetic missing |
| J2ME (`jar`, `kjx`) | FreeJ2ME-Plus (`freej2me_plus`: stable 1.53, software MIDP/DoJa rendering; the core runs `freej2me_plus-lr.jar`, built here from source and installed in `/usr/share/nuubos/emulation/freej2me/`, on a minimal OpenJDK jlink runtime, `java.base` + `java.desktop`) | GPL-3.0+, BSD-3-Clause (ObjectWeb ASM) | no savestates, cheats or RetroAchievements; saves in `saves/j2me/freej2me/`; `freej2me_system/` in the user save folder, startup OSD warnings off (patch 0001), MIDI/SMAF volume no longer applied twice (patch 0002), phone resolution auto-detected from the game assets or chosen per game/system in Game Settings (patch 0003, `freej2me_resolution = "Auto"`); LCD backlight mask disabled by default (`freej2me_backlightcolor`); no BIOS |
| TIC-80 | TIC-80 | MIT | |
| Lutro | Lutro | MIT | |

Second choices from the ARQ family (1.1.0, maintainer decision 2027-01-01):
always the last entry of a system in `cores.conf`, never the default (SRC-1
checks it). GPL-2.0 unless noted, with parts under the licences listed in each
package; each fetches the shared `Arqulators` code at the commit its version
names. Only on 64-bit consoles (`if BR2_aarch64`).

| Core | Systems |
|---|---|
| arqATR | Atari 2600, 5200, 7800, 800, XE, Lynx |
| arqCADE | Arcade, FBNeo, MAME, CPS-1/2/3 |
| arqCLSC | Intellivision, Odyssey², Channel F, Vectrex |
| arqCMDR | C64 |
| arqDC | Dreamcast, NAOMI, Atomiswave |
| arqDOS | MS-DOS, PC-98 |
| arqGBA (also above) | Mega Duck |
| arqGEN | SG-1000, Master System, Game Gear, Mega Drive, Mega-CD, ColecoVision |
| arqJ2ME (GPL-3.0) | J2ME |
| arqM68K | Amiga, Atari ST, X68000 |
| arqMOS | Supervision |
| arqMSX | MSX |
| arqN64 | Nintendo 64 |
| arqNDS | Nintendo DS (patch: the game's file is mapped, not copied) |
| arqNEO | Neo Geo, Neo Geo CD |
| arqPALM | Palm OS |
| arqPCE | PC Engine / CD |
| arqPCKT | Neo Geo Pocket, WonderSwan, Pokémon Mini |
| arqPSX | PlayStation |
| arqSAT | Saturn |
| arqSNES | SNES, Satellaview, Sufami Turbo |
| arqVB | Virtual Boy |
| arqZ80 | ZX Spectrum, Amstrad CPC, Sharp X1, PC-88 |

Not packaged, because nuubOS has no such system: arq3DO, arqAVR (Arduboy,
Uzebox), arqJAG (Jaguar), arqMDL (Sega Model 1-3), arqWASM, arqPLUG.

Decision (2026-10-06, project owner): the non-commercial cores are included
because nuubOS is distributed free of charge; they must be removed or replaced
before any commercial distribution (nuubOS itself is GPL-3.0-or-later since
2026-11-10, LICENSING.md). Every package records
its licence and licence file, so `make legal-info` lists them.

VICE ROMs (resolved 2026-10-16): upstream VICE carries the Commodore
KERNAL/BASIC/character/drive ROMs, whose copyright holder does not allow
redistribution (Debian ships VICE in contrib without them). nuubOS removes
them from the build tree and from the legal-info source archive
(`scripts/strip-commodore-roms.sh`, hooks in `libretro-vice.mk`); the core
reads them from `/userdata/bios/vice/<machine>/` and `vice/DRIVES/`, listed
as required files in the BIOS Manager (`bios.conf`).

Vectrex: vecx carries the Vectrex system ROM, whose rights holder allowed
its free noncommercial distribution.

Not shipped on purpose: blueMSX's proprietary MSX/ColecoVision BIOS images,
Hatari's capsimage (IPF) library (not free software), Drastic (closed source,
no redistribution licence). Systems still missing: EasyRPG (needs liblcf and
an ICU stack), the MAME-only machines (Apple II, CoCo, Dragon, Gamate,
Game.com, Sord M5, TI-99, TRS-80, VTech, Cassette Vision, Oric, FM Towns,
LaserActive), Moonlight and PortMaster (not emulators: product services of
their own), OpenBOR (standalone engine).

Other redistributed material:

- RetroArch 1.22.2: GPL-3.0+, with two nuubOS patches (stdin commands with
  results, Wayland EGL config for GLES2 contexts in GLES3 builds).
- `retroarch-assets` subset (Ozone, XMB monochrome icons, fallback/OSD fonts):
  CC-BY-4.0, `COPYING` installed in `/usr/share/retroarch/assets`.
- FreeJ2ME-Plus 1.53 (`libretro-freej2me-plus`): GPL-3.0+ with BSD-3-Clause
  ObjectWeb ASM code; the core and its `freej2me_plus-lr.jar` midlet runtime are
  built from source. OpenJDK JRE (`openjdk`, replaced by a minimal jlink
  runtime with `java.base` and `java.desktop`): GPL-2.0 with Classpath
  exception.
- `libretro-core-info`: MIT.
- `nuubos-emulation` data (defaults, shaders, gamepad autoconfig): written
  for nuubOS, GPL-3.0-or-later like the rest of nuubOS.

## Adding a core

1. Qualify it on H700 (full-speed library coverage, save states, input,
   suspend/resume) before bundling it; otherwise list it in `cores.conf` only
   as a downloadable alternative.
2. Add `package/libretro/libretro-<name>/` (pinned commit, licence, licence
   file), source it in `Config.in` and select it from
   `BR2_PACKAGE_NUUBOS_EMULATION`.
3. Add or reorder the system line in `cores.conf` and the row above.

Build notes: `libretro.mk` builds Makefile-based cores with `platform=unix`
and GCC 15 compatibility flags (C pinned to gnu11, old pointer/int warnings not
fatal). mGBA builds as a CMake target; PicoDrive builds without
`_LARGEFILE64_SOURCE` (it would bypass the libretro VFS); PCSX ReARMed builds
with `HAVE_PHYSICAL_CDROM=0` (its physical CD code references `dir_list_new()`
without building it, so the core failed to load).
