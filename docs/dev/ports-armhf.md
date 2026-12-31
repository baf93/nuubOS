# 32-bit ports: the downloadable runtime

Origin: PR #57 by buffgwen (multiarch rootfs proposal), reworked for 1.1
"Beacon" on 2026-12-04 (user decision: downloaded from the console, built by
us, hosted on SourceForge; offered when a 32-bit port is launched and on the
PortMaster page). The GL shim of the same PR: gl-shim.md.

## Why a download
Many PortMaster ports ship only 32-bit ARM (armhf) programs. The image is
aarch64 only; putting the armhf libraries in it would add ~70 MB to every
console for the users who never run such a port. So the 32-bit userland is
one squashfs that the console downloads on request, never part of the image
or of an OTA payload.
Since nightly 2 (user decision 2026-12-10, Discord: testers without it sent
false incompatibility reports) the download starts by itself after a
PortMaster install or update and after every PortMaster check while it is
missing (consoles that had PortMaster before), never under a session or
another job. A user who removes it from the PortMaster page gets the marker
`<ports>/.nuubos/armhf-declined` (written on RT_REMOVE, cleared on
RT_INSTALL): no automatic download after that. Checked on the RG40XX-V
(install of PortMaster 2026.06.23 -> 80 MB runtime downloaded and verified
by itself; removed -> a check does not bring it back). Host test d_portsd.py.

## In the image (nightly 2)
User decision 2026-12-13 (crathiin 2026-12-10): the runtime ships in the
image. Package `nuubos-armhf-runtime` downloads the published squashfs from
SourceForge `runtime/` (SHA-256 in its .hash; seed `dl/nuubos-armhf-runtime/`
from `output/armhf-runtime/` to skip the download) and installs it as
`/usr/lib/nuubos/armhf/<file>`, the copyright files in
`/usr/share/licenses/nuubos-armhf-runtime/` (unsquashfs of `usr/share/doc`).
Its version must match `NUUBOS_PORTS_ARMHF_FILE`. Never name a variable
`<PKG>_DIR` in a .mk: Buildroot already defines it as the build folder (it
put the file under `target/workspace/...` once). portsd: `rt_builtin()` wins
over the downloaded copy (mounted from the image), STATUS `armhf_builtin=1`,
RT_INSTALL/RT_REMOVE answer `ERR builtin`, and the next PortMaster check
deletes a copy downloaded before (80 MB back on the user's storage). Home
hides the 32-bit Support row. legal-sources.py lists the runtime's Ubuntu
source packages from `packages.lock` (already published by `publish.sh`,
295 files, reused) and leaves the squashfs out as a binary. Image and OTA
payload: +80 MB. Host test d_portsd.py; checked on the CubeXX (copy from the
download, status builtin).

## The runtime (`tools/armhf-runtime/`)
- `build.sh lock` (once per runtime version, in `nuubos-dev:0.5` as root):
  resolves the Ubuntu noble armhf packages of `PACKAGES` with apt and writes
  `packages.lock` (every binary .deb holding a file of `files.txt`, plus its
  source package, URL and SHA-256). Commit the lock.
- `build.sh build`: downloads exactly the lock (cache `dl/armhf-runtime/`,
  SHA-256 checked), copies only the files and symlinks of `files.txt` (146:
  glibc 2.39, libstdc++, SDL2 2.30, Mesa 25.2.8 EGL/GLES/gbm/Panfrost through
  glvnd, libdrm, LLVM 20, PulseAudio client, zlib), adds the armhf build of the
  GL shim (cross compiler installed in the throw-away container only) and the
  copyright files, and writes `output/armhf-runtime/nuubos-armhf-runtime-<N>.squashfs`
  (+ `.sha256`) and `sources/<package>-<version>/` (the Ubuntu source packages,
  GPL/LGPL corresponding source).
- **gzip, not xz**: the nuubOS kernel reads zlib squashfs only
  (`CONFIG_SQUASHFS_ZLIB`, like PortMaster's own runtimes); an xz image fails
  to mount with EINVAL. Version 1: 74 051 584 bytes, sha256 `3c84da4c…cdff`. Version 2 (Beacon
  nightly 1, the libraries of `sonames.txt` from the PortMaster survey:
  OpenAL, bzip2, FreeType, SDL2 add-ons, SDL 1.2...): 80 211 968 bytes,
  sha256 `8567a734…e624`. Version 3 (RC1, 2026-12-29: same packages and lock,
  only the GL shim is new, gl-shim.md "Unbound block"): 80 224 256 bytes, sha256
  `35d32cc3…2060`. Version 4 (RC2, 2026-12-31: same lock, only the GL shim is new,
  gl-shim.md, a shader's own name "texture"): 80 224 256 bytes, sha256
  `cb77d8f7…f70b`; PORT-5 on the CubeXX, 32 bit too. NOT yet on SourceForge:
  `publish.sh` before the RC2 image goes out (image builds elsewhere download it).
- `publish.sh` (`NUUBOS_SF_USER=baf93`): sources to SF `sources/` (shared with
  the images, only new folders, never changed), then the runtime to
  `runtime/`. It stops when a file of the same name is already there with other
  content: consoles pin the SHA-256, so a new runtime is a new
  `RUNTIME_VERSION` (new file name), never a replaced file.
- A new runtime: bump `RUNTIME_VERSION`, `lock`, `build`, `publish.sh`, then
  `NUUBOS_PORTS_ARMHF_FILE`/`_SHA256`/`_SIZE` in `nuubos-ports.mk`. A console
  that had the old one shows the runtime as missing until the user downloads
  it again (a 32-bit port asks for it); the install deletes every other
  `nuubos-armhf-runtime-*` file in `.nuubos` (PORT-2).

## On the console (nuubos-ports)
- The image knows only the file name, SHA-256 and size (`nuubos-ports.mk`,
  `-D` to portsd and nuubos-portmaster-get) and has the empty mount points
  `/usr/lib/arm-linux-gnueabihf`, `/usr/share/glvnd/egl_vendor.d` and the
  `/lib/ld-linux-armhf.so.3` symlink.
- `nuubos-portmaster-get runtime-install <root>`: downloads
  `downloads.sourceforge.net/project/nuubos/runtime/<file>` to
  `<root>/.nuubos/<file>.part` (needs 160 MB free), checks SHA-256, fsync,
  rename. `runtime-remove` deletes `nuubos-armhf-runtime-*`.
- portsd: `RT_INSTALL` / `RT_REMOVE` / `RT_CANCEL` (one helper job at a time
  with PortMaster's, never during a session), STATUS `armhf=`,
  `armhf_job=idle|installing|removing`, `armhf_progress=`, `armhf_error=`
  (`network|space|checksum|write`; a cancel is no error), `armhf_size=`.
  `nuubos-portsctl armhf install|remove|cancel`.
- Every session (a port, and since nightly 4 PortMaster's interface too: harbourmaster lists armhf, and with it every 32-bit-only port such as Shovel Knight and AM2R, only when `/lib/ld-linux-armhf.so.3` resolves; Discord 2026-12-18) mounts the squashfs on `/run/nuubos/ports-armhf` before the
  fork and bubblewrap binds its `usr/lib/arm-linux-gnueabihf` and
  `usr/share/glvnd` read-only over the mount points; unmounted when the
  session ends (and on a failed fork). Nothing is mounted outside sessions.
- Launch check: a port's folder comes from its script's `GAMEDIR=".../ports/<name>"`;
  every ELF executable there (3 levels, 4000 entries at most) is read: 32-bit
  ARM executables and no AArch64 one = 32-bit only. Without the runtime,
  LAUNCH/LAUNCH_GAME answers `ERR armhf`. Scripts without GAMEDIR are not
  judged.

## UI
- PortMaster page (installed state): row "Download 32-bit Support" (caption
  with the size) or "Remove 32-bit Support" (second press); the download shows
  the page progress bar, A cancels; failures as a warning chip. Strings
  1502-1508.
- Home: a port launch answered `ERR armhf` opens the PortMaster page on that
  row with the notice "This port needs 32-bit support: download it here".
- Web panel: no PortMaster section, so nothing there.

## Tests
- Host: `tests/qa/host/d_portsd.py` (fake helper: install with progress,
  cancel, busy refusal, remove).
- Console: PORT-2 (rc): a 32-bit-only test port (`tests/qa/device/qa-armhf.c`,
  built by `tests/qa/device/build.sh`) refused with `ERR armhf`, the real
  download from SourceForge, the port loads SDL2/EGL/GLESv2/libstdc++ from the
  runtime, unmounted after the session, removed. A runtime the user already had
  is set aside and put back.

## Known limits
- Only what `files.txt` lists: a port needing another 32-bit library fails on
  its own (look at its log; add the library, new runtime version).
- The 32-bit Mesa is Ubuntu's 25.2.8 without our Panfrost patches (perf-power.md):
  32-bit 3D ports may be slower than 64-bit ones.
