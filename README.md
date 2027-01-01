# nuubOS

<p align="center"><b>Small System. Big Adventures.</b></p>

<p align="center"><a href="https://nuubos.github.io"><img src="https://nuubos.github.io/img/tv_home_recent.png" alt="nuubOS Home" width="820"></a></p>

A free operating system for retro gaming. Switch the
console on and you are on Home, with the games you played last. Everything works with the
buttons, on the console's screen and on a TV.

**[Website](https://nuubos.github.io)** ·
**[Download](https://nuubos.github.io/)** ·
**[User guide](https://nuubos.github.io/docs/How-Do-I)** ·
**[Discord](https://discord.gg/VHfUANfVvX)** ·
**[Roadmap](ROADMAP.md)** ·
**[Technical documentation](docs/technical/README.md)** ·
**[Licensing](LICENSING.md)**

| Version | For | |
|---|---|---|
| **1.0 "Atlas"** | Everyone | The stable release |
| **1.1 "Beacon" RC 3** | Testers | [What's new](https://nuubos.github.io/docs/Nightly-and-RC-Notes) |

> nuubOS does **not** include games, BIOS files or any other copyrighted material, and is
> against piracy. You add your own, legally obtained.

## Highlights

What is marked *(1.1)* is in the nightlies now and in the next stable release.

- **Home**: the games you played last, your systems and collections, covers, tags, search,
  and a Quick Menu that works everywhere, in games too.
- **Games**: 80+ systems, already tuned for your console. Save states with a picture and the
  time, settings and buttons per game and per system, CRT and LCD looks, bezels,
  RetroAchievements (Hardcore Mode and offline unlocks), cheats, disc change, netplay on
  your Wi-Fi.
- **Emulators**: RetroArch cores, plus PPSSPP and Flycast as standalone emulators, Vulkan
  by default, and your own emulators and shaders *(1.1)*.
- **Ports**: PortMaster installs PC games made for handhelds, each in its own sandbox,
  32-bit ones too *(1.1)*. Native PICO-8 with your own copy, and Java phone games *(1.1)*.
- **PC streaming**: Moonlight and Steam Link.
- **Media**: music and video from the card, your network or Jellyfin. Music keeps playing
  with the screen off or during a game. KOReader for books and comics *(1.1)*.
- **Profiles**: everyone has their own saves, language, look and settings.
- **Themes** *(1.1)*: colours, fonts, sounds and layout, with Theme Studio, an editor in
  your browser.
- **Fast start** *(1.1)*: from off to Home in about two seconds. **HyperSleep**: almost no
  battery used while the console sleeps.
- **TV**: up to 1080p over HDMI with a Home made for it, and screen casting to Chromecast,
  Miracast and DLNA.
- **Sync and files**: Syncthing between your consoles, a web control panel, SMB, SFTP, and
  a USB cable *(1.1)*. Tailscale, and ZeroTier *(1.1)*, from outside your home.
- **Two cards**: a games card from most other firmwares works as it is.
- **Updates and backup**: signed updates over Wi-Fi. If one does not start, the previous
  version comes back. Automatic backup of the whole console.
- **29 languages. No ads, no telemetry**: see [privacy](docs/privacy.md).

## Supported devices

Today, every Anbernic handheld with the H700 chip:

RG28XX · RG34XX · RG34XX SP · RG35XX 2024 · RG35XX H · RG35XX Plus · RG35XX Pro ·
RG35XX SP · RG40XX H · RG40XX-V · RG CubeXX · RG SP

One image works on all of them. You write your model's name once, when you prepare the
card: see [Supported Devices](https://nuubos.github.io/docs/Supported-Devices) for the
exact names. More devices are on the way: see the [Roadmap](ROADMAP.md).

## Quick start

1. Download the image from the [website](https://nuubos.github.io), stable or release candidate.
   Every version is also on [SourceForge](https://sourceforge.net/projects/nuubos/files/).
2. Write it to a microSD card (8 GB or larger) with
   [Raspberry Pi Imager](https://www.raspberrypi.com/software/): *Choose OS* →
   *Use custom* → the downloaded file. Answer *No* if Imager offers OS customisation.
3. Open the small `NUUBOS_BOOT` partition on the card, edit `nuubos.cfg` and set your
   device, for example `DEVICE=rg40xx-v` (Windows line endings, spaces and quotes are
   fine).
   Some models were sold with a newer screen: if the screen stays black or shows
   garbled colours, use the variant name instead, for example
   `DEVICE=rg40xx-v-v2` (see
   [Supported Devices](https://nuubos.github.io/docs/Supported-Devices)).
4. Put the card in slot 1 (SD1) and switch the console on. The first boot sets up the
   storage and opens the setup wizard.

Full instructions: [Installation](https://nuubos.github.io/docs/Installation).

## No games, no BIOS, no copyrighted content

nuubOS is an operating system only. **It does not include, download or link to any
games (ROMs), BIOS or firmware files, or any other copyrighted content** you do not
have the right to use. You add your own files, legally obtained, for example dumped
from cartridges, discs and consoles you own, or free homebrew: see
[Adding Games](https://nuubos.github.io/docs/Adding-Games) and
[BIOS Files](https://nuubos.github.io/docs/BIOS-Files). Issues, pull requests
and discussions asking for or sharing such files are closed and removed.

nuubOS is free, open-source software and is **never** sold or distributed with
copyrighted games or BIOS files. Any commercial device sold pre-loaded with games
using the nuubOS name is unauthorized.

## Building from source

The build runs in a Docker container with Buildroot. See
[Building](docs/technical/building.md). In short:

```sh
./scripts/bootstrap-buildroot.sh   # Buildroot 2026.08 into external/buildroot
./scripts/dev.sh                   # builds the nuubos-dev:0.5 container, opens a shell in it
./scripts/compile.sh               # inside the container: full image build
```

A first build takes several hours.

## License

nuubOS is **free and open-source software** under the
[GNU General Public License v3.0 or later](LICENSE). nuubUI and the Quick Menu are
GPL-3.0-only, because they are built with the Slint toolkit. All bundled third-party
software keeps its own license; some bundled emulators forbid commercial use under
their own terms. See [LICENSING.md](LICENSING.md).

nuubOS is an independent project. It is not affiliated with Anbernic, Valve, NVIDIA,
Google, Microsoft or the RetroArch project.

<sub>Screenshots show free homebrew games under their own licenses: *Tobu Tobu Girl* and *Tobu Tobu Girl Deluxe* by Tangram Games ([CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)), *µCity* by Antonio Niño Díaz (GPL-3.0+), *Libbet and the Magic Floor* (zlib), *Concentration Room* and *Thwaite* (GPL-3.0+) by Damian Yerrick. Music: Kevin MacLeod, incompetech.com (CC BY 4.0).</sub>
