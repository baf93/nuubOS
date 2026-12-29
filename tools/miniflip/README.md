# Miyoo Mini Flip: port work area

Sources of the work described in `docs/dev/miniflip.md`; temporary, until the port enters the common build.
The scripts expect to live in `~/nuubos-diag/miniflip` (copy this folder there), next to `src/` and `build/`.

- `patches/linux/miniflip` of the repo: SSD202D support on plain Linux 7.4 (from linux-chenxing, plus our drivers), written by `export-patches.sh`; `build/linux-7.4.config`: its configuration.
- `qemu-flash.patch`: changes to the QEMU tree with the Miyoo Mini model; `docker/`: build container (`miniflip-dev:1`).
- `trial/`: module that starts our kernel from the stock system, no flash write. `firstday/`: script that reads a new console.
- `giorno/`: first start without a serial port and the first-day cards. `boot/`: start from the card at every power on. `ge/`: 2D engine. `all.sh`, `again.sh`: every test, two at a time.
- `autotest*.sh`, `mkinstall.py`: automatic start through U-Boot. `run74.sh`, `rootfs/`: small test system; `sleep74.sh`: lid, power key and deep sleep. `window.sh`: emulated console on the PC.

Not here, never to be added: Miyoo firmware and files, SigmaStar libraries and headers. busybox goes in the two `.tmp_update` folders.

Bases: Linux 7.4 plain; QEMU github.com/kvnshroom/qemu `904f6055a48a`; vendor kernel github.com/shixmzh/ssd202d-kernel-4.9 `a5d1919bf475`.
