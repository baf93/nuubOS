# Releasing

How the maintainer publishes a nuubOS image and its over-the-air update. The same
steps serve the Nightly, RC and Stable channels.

## Before you start

- The tree is committed and pushed: the image records `git describe`, and a
  `-dirty` build must not be published.
- No other build runs on `output/`.
- GitHub CLI installed and signed in with write access: `gh auth status`.
- The release passphrase is at hand (the maintainer's password manager).

## 1. Build the image for the channel

The device's default channel is compiled into `nuubos-update`. Build it for the
channel you publish on, then the image:

```sh
./scripts/compile.sh NUUBOS_UPDATE_DEFAULT_CHANNEL=nightly nuubos-update-rebuild
./scripts/compile.sh
./scripts/compile.sh legal-info
```

(in the development container, see [building.md](building.md)). The build serial
(`/usr/share/nuubos/build-serial`) is set when the rootfs is generated; it orders
releases on the devices.

## 2. Qualify

No separate pass (maintainer decision, 2026-10-24): every change is deployed and
checked on the development console while it is made (RG CubeXX), so a Nightly or an
RC is the tree already tested there, and a Stable release follows the release
candidates that the community has tested on their devices.

## 3. Create the release files

```sh
tools/ota/make-update.sh ~/nuubos-release nightly ~/nuubos-release-notes.txt
tools/ota/add-image.sh ~/nuubos-release
```

- Download hosts: the manifest's signed `sources=` lists SourceForge and GitHub by default (since nightly 4); consoles that install the release ask both at every check and keep the newest. `NUUBOS_UPDATE_SOURCES="https://host1/path ..."` in front of `make-update.sh` replaces the list (keep GitHub's address with its trailing `/`: older consoles skip it without).
- `make-update.sh` asks for the passphrase, checks it against `update-key.pub`,
  compresses `rootfs.ext4` into the payload and signs the manifest. The notes file
  is plain text, at most 4000 bytes, one item per line: it appears on the console
  under Software Update → What's New.
- `add-image.sh` adds the flashable `.img.xz`, the `legal-info` tar (licenses,
  manifests, the patches of every package, the sources of nuubOS' own programs and
  `SOURCES.txt`, which lists every upstream source archive with its SHA-256), the
  third-party notices and `SHA256SUMS`. The upstream source archives that a license
  asks for go to `~/nuubos-release/sources/`: `publish-sf.sh` uploads the new ones
  to the shared SourceForge folder `sources/`, where every release finds them
  (since 1.0.0-rc.6; never delete a folder there while a release using it is
  offered). Archives under permissive terms only, the binary-only firmware and the
  build tools are not published; their licenses are.
- Optional: `~/nuubos-release/github-notes.md` becomes the GitHub release text
  (installation steps, checksums). Without it, the console notes are used.

## 4. Publish

Nightly and RC releases go to SourceForge only (`NUUBOS_PUBLISH_HOSTS=sf`);
GitHub Releases carry the stable releases (maintainer decision, 2026-12-24;
nightly 3 also went to GitHub only because SourceForge's upload server was down).
Consoles keep asking every host of the manifest's signed `sources=` list and keep
the newest manifest, so a host without the release does no harm.

```sh
git push
NUUBOS_SF_USER=<sourceforge user> tools/ota/publish-all.sh ~/nuubos-release
```

`publish-all.sh` runs `publish-sf.sh` and `publish.sh`, each on its own: if one host
fails, the other is still published; run it again with `NUUBOS_PUBLISH_HOSTS=sf` or
`github` for the one that failed. `publish-sf.sh` uploads `v<version>/` (payload,
image, legal-info, checksums and the notes as `README.txt`) with rsync over SSH,
then the manifest and signature to `channel-<channel>/`. `publish.sh` does the same
on GitHub: the versioned release, then the manifest in the `channel-<channel>`
release. The payload always goes up before the manifest. Devices on that channel
see the update at their next check (within a day, or at once with Check).

A test build for a few people goes up as an image only: `NUUBOS_SF_IMAGE_ONLY=1` in
front of `publish-sf.sh` leaves out the payload and the channel, so no console is offered
it as an update (first used for `1.1.0-nightly.20270101`, maintainer decision, 2027-01-01).

Space out the GitHub steps (account suspended on 2026-10-30 after a burst of
automated actions on release day).

## 5. After publishing

- Check from a device on the channel: Settings → System → Software Update → Check.
- Update the website (repo `nuubos/nuubos.github.io`, a push to `main` publishes it): the
  download buttons in `src/components/releases.js`, `docs/Releases.md`,
  `docs/Known-Issues.md` and the pages of what changed. The versions table in README.md
  follows.
- Release notes are on two pages there: a stable version goes at the top of
  `docs/Release-Notes.md` (it sums up its nightlies and release candidates); a nightly or
  a release candidate goes at the top of its version in `docs/Nightly-and-RC-Notes.md`,
  which keeps them all.
- Every page of the guide says its versions (`versions` in its front matter). At a stable
  release, review the "1.1 only" pages and the 1.1 marks.

## Legal-info of older releases

Up to 1.0.0-rc.5 the legal-info came in parts with all sources inside:

```sh
cat nuubOS-<version>-legal-info.tar.part* | tar -xf -
```

## Versions and channels

nuubOS uses [Semantic Versioning](https://semver.org): `MAJOR.MINOR.PATCH`.

| Channel | Version | Example | Meaning |
|---|---|---|---|
| Stable | `X.Y.Z` | `1.0.0`, `1.0.1` | qualified on every Tested device (README) |
| RC | `X.Y.Z-rc.N` | `1.0.0-rc.1` | release candidate N of `X.Y.Z`: bug fixes only |
| Nightly | `X.Y.Z-nightly.YYYYMMDD` | `1.0.0-nightly.20261020` | development build towards `X.Y.Z`, UTC build date |

- Exception for 1.0.0 (maintainer decision, 2026-10-24): `1.0.0-rc.3` also brings
  PortMaster and the A/B button swap in the menus, the most requested features
  (per-system settings, planned too, moved after 1.0.0); `1.0.0-rc.4` (maintainer
  decision, 2026-10-26) brings the bug fixes from RC3 plus four small community
  requests: power key short press = Sleep, a terminal app, hiding RetroArch from the
  Quick Menu, disc change for multi-disc games in the Quick Menu. While it was being
  prepared the maintainer added more community requests (2026-10-27..30): system
  settings and controls per game and per system, frameskip and resolution per game,
  data and ports on SD2, offline achievements, PSP games in a folder, advanced
  metadata search, cover region, volume button step, vibration intensity, picture
  position, Wrap Around Rows, Syncthing ROM folders, OpenSSL 4 and the melonDS
  performance work. `1.0.0-rc.4` was released ahead of its 2026-11-02 target
  (maintainer decision, 2026-10-30); features freeze after it. `1.0.0-rc.5`, the
  last RC, brings bug fixes plus one exception: a reorganization of Settings
  (docs/dev/open-items.md). `1.0.0-rc.6` (maintainer decision, 2026-11-29): the
  candidate for `1.0.0`, bug fixes plus a smaller legal-info (shared sources); a
  week of community testing with no regressions, then `1.0.0`. `1.0.0` itself may
  differ from RC6 by small bug fixes found that week (maintainer decision,
  2026-11-29) and by one exception: the release's easter egg (Atlas, a dot-matrix
  globe on the splash panel, from System Information).
- Qualification (maintainer decision, 2026-10-27): "Tested" = the maintainer's
  RG40XX-V, RG CubeXX and RG35XX Pro; every other board stays "Community tested"
  or "Supported, not tested", also for 1.0.0, until more people officially join
  the development team.
- `PATCH` = bug fixes only, `MINOR` = new features, `MAJOR` = an incompatible change
  (a new SD card layout, a reflash needed).
- Codenames (maintainer decision, 2026-11-29): every `MAJOR.MINOR` gets a codename,
  in alphabetical order: 1.0 Atlas, 1.1 Beacon, then Compass, Driftwood, Ember…
  The version number stays what consoles compare; the codename names the release
  ("nuubOS 1.1.0 Beacon") and the development branch of that version (`beacon`,
  no date: the date is only in the nightly builds' version). `main` carries the
  current version and its bug fixes; features for the next one go to its branch.
- Branches (maintainer decision, 2026-12-04): from 1.0.0 on, `main` is the stable
  release: only what ships (the current version and its `PATCH` fixes). Every new
  version is developed in its own codename branch, opened from `main`, and merged
  into `main` when it is released; the next codename branch opens then. `main` is
  protected on GitHub (ruleset "main": no force push, no deletion).
- A new codename branch starts with a version update (maintainer decision,
  2026-12-04): before any feature work and before its first nightly, every
  pinned component (Buildroot and toolchain, kernel, U-Boot, Mesa, libraries,
  services, RetroArch, emulators and libretro cores) is brought to its latest
  upstream release, one block at a time with the QA suite after each, and the
  nuubOS patches are re-checked (dropped when upstream has them, ported
  otherwise). The inventory of pinned versions against upstream comes first:
  `tools/versions/check.sh` (table in `output/versions/versions.md`).
- `VERSION` holds the release in preparation: `1.0.0-rc.1` while RC 1 of 1.0.0 is
  being prepared, `1.0.0` for the stable release. Bump it in the commit that cuts
  the release (`1.0.0-rc.1` → `1.0.0-rc.2` → `1.0.0` → `1.0.1-rc.1` or `1.1.0-rc.1`).
- The image's channel (`NUUBOS_UPDATE_DEFAULT_CHANNEL`, installed as
  `/usr/share/nuubos/release-channel`) decides the version written to
  `/etc/os-release`: a nightly build takes `X.Y.Z` from `VERSION` and adds the build
  date; an RC build needs `VERSION` = `X.Y.Z-rc.N`, a stable build `X.Y.Z`. A
  mismatch stops the image build, so an image cannot carry the wrong version.
- The release tag is `v<version>` (`v1.0.0-rc.1`, `v1.0.0-nightly.20261020`), the
  files `nuubOS-<version>-…`. One nightly per day; a second one the same day needs a
  new build the next day or a `VERSION` bump.
- Devices order releases by the build serial (`/usr/share/nuubos/build-serial`,
  seconds since 1970 at image build), never by the version text: a nightly built
  after an RC is newer for the nightly channel.
- What a console shows (System Information, Software Update, Web administration;
  maintainer decision, 2026-12-26): `1.1.0 • "Beacon"`, `1.1.0-rc1 • "Beacon"`,
  `1.1.0-20261224 • "Beacon"` for stable, RC and nightly, never the commit (that is
  in the diagnostic report). `scripts/version-label.sh` makes it from the version and
  `CODENAME` (the repository's root; change it when a codename branch opens),
  post-build.sh installs it as `/usr/share/nuubos/version-label`.
- Before 2026-10-20 every image was `0.5` (tags `v0.5-<serial>`).
