# Miyoo Mini Flip (SigmaStar SSD202D): port notes

Sources in `tools/miniflip` (work area `~/nuubos-diag/miniflip`). Branch `miniflip`, worktree `../nuubOS-miniflip`, from beacon `68dfcbf` (2026-12-28). No console here yet: everything
below comes from sources and other people's notes. "Plus" = seen on the Mini Plus, to be checked on the Flip.

## Decisions (user, 2026-12-28)
- Only the Mini Flip for now. The kernel is the same version as the H700 one (7.4 today), moved together; 6.5 is only for the first tests.
- Mainline kernel is the goal. Miyoo's kernel (4.9.84) is the springboard and the term of comparison, not the end.
- No serial adapter. Nothing written to the internal flash.
- One nuubOS for H700, Mini Flip and later Raspberry Pi: one code base, same functions (less only what the hardware cannot do). A build takes its platform's drivers and hardware description (`board/nuubos/platform/<name>`, `patches/linux/<name>`), nothing else differs. This branch is temporary: back into the common one in small steps after RC1.
- Until RC1 is out: no builds in `output/h700`, no CubeXX, no changes in the main tree.

## Boot
- 16 MB SPI NOR (W25Q128 on the first Mini), read first at power on: IPL, IPL_CUST, MXP table (0x20000), U-Boot 2015.01, its environment (0x5f000, 4 KB), kernel (0x60000, 2 MB), logo (0x270000, 0x20000), rootfs (mtdblock4, squashfs). `bootdelay=0`.
- No SD boot in the stock `bootcmd`. Other firmwares (Onion, RedOnion, Allium) carry no kernel: the stock system runs `/mnt/SDCARD/.tmp_update/updater`.
- That hook loads a module of ours, which puts the mainline kernel in memory and jumps to it (what kexec does): works in QEMU from the official system, see "Trial start". Failure = power off, take the card out.
- `runtime.sh` or `updater` in `.tmp_update`: stock runs `runtime.sh` again and again while the folder is there and never reaches its menu, so our script moves the folder away first; after `updater` stock deletes the whole folder.
- kvnshroom/miyoo-mini-plus-linux: modules load in QEMU (vermagic `4.9.84 SMP preempt mod_unload ARMv7 thumb2 p2v8`), the jump is not written there. Public vendor config (`infinity2m_ssc011a_s01a_fastboot_defconfig`, shixmzh/ssd202d-kernel-4.9; not certainly the Flip's): KALLSYMS_ALL=y, no MODULE_SIG, DEVMEM without STRICT, but no HOTPLUG_CPU (the second core must be parked by us).

## Writing the internal flash (for later, if ever)
1. Stock updater in U-Boot: `miyoo285_fw.img` on a FAT32 card, charger, MENU if needed (`sdstar`, runs the script inside the image). Needs a working U-Boot. Also the way back to stock if only the system is damaged.
2. From the running Linux: `/dev/mtd*` (vendor driver MS_FLASH_ISP). Same limit: a bad IPL/U-Boot leaves nothing to start.
3. U-Boot console: needs a serial adapter.
4. Programmer (CH341A class, 3.3 V) on the chip, console open: the only one that should recover a dead U-Boot. Needs a dump of the same unit made before.
- miyoo-oss/buildroot_miyoomini replaces U-Boot with way 1 on the Plus; its README says it bricks, and it needs a serial console to start.

## Mainline
- torvalds/linux: Miyoo Mini board file with little more than the serial port. linux-chenxing (`mstar_v6_5_reorder`, last commit 2026-07; `mstar_v6_7_rebase`): nodes for display, 2D engine, USB, audio, video decoder; how well they work is unknown.
- Real first Mini, 2022 (chenxing discussion 41): SD, most keys, framebuffer if U-Boot had lit the panel. Audio "a massive pain". Plus: 6.5 in QEMU only. Flip: nothing found.

## Vendor kernel
- Plus boot arguments: `mma_heap ... sz=0x1500000` (21 MB for MI) + `mmap_reserved=fb` 3 MB. Room for us ~60 MB, not the ~85 of minimal-stack.md.
- Public config has no ext4, overlayfs, DRM, swap, HZ=100; other firmwares do use swap, so the real config differs.
- Panel mounted 180 degrees round. `/dev/fb0` works without MI libraries (Allium). Audio goes through `libmi_ao`.
- SigmaStar's MI headers forbid copying and distribution: never in the repo or image; use the ones on the console.
- Flip: id 285, lid at `/sys/devices/soc0/soc/soc:hall-mh248/hallvalue`.

## What makes the port worth it (user, 2026-12-28)
A complete system without rough edges in daily use, which the other firmwares do not give there; not more games.
Release only if, measured on the console against stock, Allium and RedOnion:
- closing the lid sleeps and opening it wakes, every time, with a game open too; the game and its sound go on;
- battery lost in one night of sleep, hours of play, time to wake: better, with figures;
- not hotter in the same game; the clock follows the need; steady frames and sound.
Sources: the public vendor config has SUSPEND and THERMAL off (the Flip's own: to be read). The vendor tree has suspend
code for this chip (`arch/arm/mach-sstar/infinity2m/pm.c`, `sram.S`); chenxing has it for the MSC313 (`arch/arm/mach-mstar/pm.c`,
RAM in self-refresh), to be ported. chenxing's clock table goes to 1.8 GHz with 1.0 V at every step: lower voltages at low
clocks are the thing to try for battery and heat.

## Order
1. QEMU (kvnshroom/qemu, `-M miyoomini-plus`): vendor kernel -> module -> mainline. Decides everything.
2. Console: read-only collection (flash dump twice, `/proc/config.gz`, cmdline, kallsyms, iomem, modules, MI libraries), then the same jump.
3. Drivers: display + backlight, audio, Wi-Fi, power off, sleep.
4. nuubOS on top, 32 bit, after RC1.

## The Flip's own firmware, read on the PC (2026-12-28)
`miyoo285_fw.img` 202510011046 (sprigUI releases), kept with the tools in `~/nuubos-diag/miniflip`, never in the repo. The U-Boot
was disassembled; nothing below was tried on a console.
- The image starts with a plain U-Boot script (first 0x4000 bytes, `build:` line, `%` ends it) run line by line by `sdstar`. No check of a signature seen on the script.
- Before anything else U-Boot (0x109c) does: charger connected? no -> normal start. Reads the first 4 KB of `miyoo285_fw.img`. No `miyoo_version` in the environment or no `build:` -> normal start. MENU held, or `build:` different from `miyoo_version` -> sets `miyoo_version`, **writes the environment (4 KB)**, runs `sdstar`.
- So a script with `fatload` + `bootm` should start our kernel with no Miyoo kernel, only with the charger, and never without that 4 KB write.
- This check comes before `bootcmd`: a wrong `bootcmd` can be put right with the official image, as long as U-Boot and `miyoo_version` are there.
- Kernel 4.9.84 #1313 (2025-10-01), gcc 8.2.1, no embedded config; no suspend, thermal, zram, ext4, overlayfs strings; swap yes. Arguments: LX_MEM 127 MB, MI heap 21 MB, fb 3 MB. `dispout=LCD752560`.
- Stock `bootcmd` sleeps 1.4 s in total.
- The built-in default environment is only `bootdelay` and `baudrate`: with a damaged environment (bad CRC, e.g. power lost during that write) neither the normal start nor the SD update runs; programmer or serial needed.
- Open: the U-Boot has code that authenticates the kernel ("Authenticate KERNEL failed!"); whether it is active on the Flip (fuse) is unknown and decides if our kernel is accepted.
- Ways in, in order: (a) hook of the stock system + jump module, no flash write; (b) our own `miyoo285_fw.img` with MENU + charger, for driver work; (c) `bootcmd` that tries the card first, stock one after it: direct start, 4 KB changed once. (b) and (c) only after a dump, a rehearsal in QEMU and the user's OK.

## Tried in QEMU with the Flip's real U-Boot (2026-12-28, `~/nuubos-diag/miniflip`: prep.sh, case.sh)
Model of the Mini Plus, charger always connected. The card needs an MBR; this U-Boot has no `echo`.
| Environment | Card | Result |
|---|---|---|
| good | our script, other `build:` | script runs; 4 KB at 0x5f000 erased and written first |
| good | same `build:` | normal start, flash untouched |
| good | same `build:`, MENU | script runs, 4 KB rewritten |
| good | none | normal start |
| half written (bad CRC) | same `build:`, with and without MENU | file read, then refused: U-Boot prompt on the serial port |
So Miyoo has one copy of the environment, erase then write, no fallback. A damaged one needs a serial adapter (the prompt is there: setenv, saveenv) or the programmer, not the programmer only.
Our kernel from the card, no Miyoo kernel (same day): `fatload mmc 0 0x22000000 nuubos.img; bootm 0x22000000` in the script starts
Linux 6.5 (kvnshroom's branch, legacy uImage = zImage + dtb of the Plus, `ARM_APPENDED_DTB` + `ARM_ATAG_DTB_COMPAT`) up to the missing
root file system: both CPUs, DRM. Only 0x5f000-0x5ffff changed in the flash. Trap: `earlycon=uart8250,mmio32,0x1f221000` hangs it
at the first line (early_serial8250_write). Not shown by the model: whether a real Flip accepts an unsigned kernel, the Flip's panel (752x560), speed.
Next: root file system on the card; `bootcmd` that tries the card first (way c) and its recovery script.

## Linux 7.4 (2026-12-28, `~/nuubos-diag/miniflip/src/linux-74`, base tag = plain 7.4, port = uncommitted diff)
Chenxing's 6.5 support moved to 7.4: compiles, and starts in QEMU directly and through the Flip's U-Boot from the card. Both CPUs,
SD card, AXP223, audio driver probe, display up to `fb0`. Tools: `kbuild.sh` (build), `t74.sh` (both boots side by side).
- Left out on purpose: the SPI flash write driver (our kernel must not be able to write the internal flash), MIPS, NAND, crypto, staging, net, musb.
- Left out, to do: hierarchical interrupts in gpiolib ("failed to allocate parent hwirq 73" on gpio-msc313-pm: needed for the lid).
- 7.4 traps: a DRM bridge must come from `devm_drm_bridge_alloc()` (else refcount warning, then Oops) and needs the three `atomic_*_state`
  callbacks (else a jump to 0 in drm_bridge_attach); `DRM_PANEL_SIMPLE` needs `BACKLIGHT_CLASS_DEVICE`, without it the panel is dropped silently from the config.
- "cpufreq ->get() failed" and "Reboot failed" are there with 6.5 too.

## The Flip's hardware, from its official image (2026-12-28, device tree and scripts, not seen on a console)
- Screen 752x560, 32 bit; the stock images are called `_flipped`: the panel is probably mounted upside down, to check.
- Wi-Fi: Realtek 8188FU on USB, as the Plus: MainUI and Miyoo's factory test (`20251001 Firmware.zip`) load `8188fu.ko`; power through the AXP. Mainline `rtl8xxxu` has it. The SSW101B files in
  `miservice` look like leftovers of the SigmaStar kit (if it were that chip: github.com/angeloc/ssw101b, GPL, mac80211, Linux 7.2).
- Lid: `hall-mh248` on GPIO 35 (PAD_TTL16), interrupt; state in `/sys/devices/soc0/soc/soc:hall-mh248/hallvalue`. 0 = closed, 1 = open (its interrupt handler sends the power key on 0 with the screen lit, on 1 with it dark).
- Keys, all active low, polled every 10 ms (table in the code of gpio-keys-polled, 0x190376 of the unpacked kernel; the 100 ms of its device tree are not used):
  up 1, down 69, left 70, right 5, A 8, B 6, X 9, Y 7, start 10, select 11, menu 12, L 13, L2 14, R 90, R2 47, power 71, vol- 42, vol+ 43.
  **Not as on the Plus: A/Y, L/L2 and R/R2 are swapped.** Some early units are said to have L and R reversed: to check on the console.
- Headphones: GPIO 45, 0 = plugged in. Amplifier: GPIO 44, 1 = on. keymon looks every 0.5 s and turns the amplifier on only with no headphones and a volume above 0.
- GPIO 86 = LED, blinked by keymon at 1-5 % of battery when not charging (which level is "on": to check). Next to it GPIO 85 is the main supply, never low.
- GPIO 48 low = vibration motor on, fed by the AXP's dldo4 at 3.3 V. Wi-Fi power: dldo1 + dldo2 at 3.3 V.
- Backlight: PWM 0 at 800 Hz, duty 4 10 20 30 40 50 60 70 80 90 100 % (table in keymon). The Plus file had 20 kHz and "only the top level lights the panel": likely the reason.
- Charge current set by `axp_test poweron`: 1800 mA. Volume: mixer control 6, level 0..20 -> 40 + level * 63 / 20 (40..103).
- Battery percentage: only the AXP's own gauge (register 0xB9), no curve in Miyoo's programs. Mainline `axp20x_battery` reads the same register.
- CPU, vendor device tree: 400, 600, 800, 1000 MHz at 0.90 V, 1100 and 1200 MHz at 1.00 V. Mainline's table has nothing at 0.90 V, 1.00 V from 800 MHz up and overclocks to 1.7 GHz: replaced for the Flip.
- Chip temperature: SAR channel 6, vendor formula (1370 * (400 - raw) + 25000) / 1000 degrees; mainline had 1220 (older chips). Its base device tree has the critical trip at 700 degrees (a zero too many).
- Core voltage: one pin (72), 0.90 / 1.00 V. PMIC on i2c-1 as the Plus.
- Panel, from the `LCD752560` entry in the logo partition (0x5d4; the U-Boot picks it with `dispout`): MIPI, 2 lanes, 60 Hz, total 950x580,
  H sync 4 / back 100, V sync 4 / back 6 / front 10, plus the init sequence. The MIPI part says front porch 80 (total 936): 950 or 936 to be settled on the console.
- The official kernel and U-Boot carry no signature (the uImage ends where the partition data ends): the "Authenticate KERNEL" code is almost surely unused.

- Stock `bootcmd`: GPIO 73 1 / 0 / 1 (50, 150, 200 ms), 85 1, `bootlogo`, `mw 1f001cc0 11`, kernel from flash, 1 s wait, GPIO 4 1 (backlight), `bootm`. Ours does the same without the 1 s wait.
- Miyoo's RetroArch ("pure system" package) shows its picture with the 2D engine (`MI_GFX_BitBlit`), 32 bit cores. Our kernel has a driver for it (`mstar_ge.c`: copy, stretch, 180 degree rotation).

- Stock `main` stops early if the card has `miyoo285/exit_on_stage1`, `2` or `3`: a way to keep the stock system quiet for the first-day script. The card's `miyoo285/app` replaces keymon, MainUI, audioserver.
- Not to be confused: the Miyoo **Flip** (my355, RK3566, 64 bit, e.g. the Zlyme system) is another console.

## Drivers for the Flip in our 7.4 (2026-12-28)
- `panel-miyoo-mini-flip.c`: init sequence from the logo partition; the first enable leaves U-Boot's picture alone, a later one resets and starts the panel. `mstar_dsi.c`: moves the link between video and
  command mode. Off and on passes in QEMU (`blank-unblank`, no DSI timeouts), after wiring the DSI interrupt in our QEMU copy.
- `msc313-bach.c`: `audio-routing` turns the amplifier on only while something plays; `hp-det-gpios` gives the usual jack input device and turns the `Speaker` pin off with headphones in, as on H700, so audiod needs no change
  for the jack. Passes in QEMU: playing -> amplifier on, headphones -> off, out again -> on, silence -> off (keys `h` and `l` of our QEMU copy = headphones, lid). The volume control is not matched to audiod yet.
- CPU table, temperature slope, thermal trips (80 / 90 / 110 degrees, a first guess), battery LED: in the Flip's dts.
- `clk-msc313-cpupll.c`: `determine_rate` stepped the divider the wrong way when the rate was too high; fixed.
- No Bluetooth: the 8188FU is Wi-Fi only and the official kernel has no Bluetooth driver (the word is only in MainUI's texts).
- USB host: `ehci-mstar.c` (new, small) on the hooks 7.4 already has for this controller family (Faraday FUSBH200); only the register access in 16 bit halves is ours (`USB_EHCI_RIU_MMIO`).
  Passes in QEMU with a high speed disk, write and read back (FUSBH200 model wired to our copy). The Wi-Fi chip itself is not modelled: `rtl8xxxu` + `rtlwifi/rtl8188fufw.bin` on the console.
  Its supplies dldo1/dldo2 are still always on: to be switched with Wi-Fi and sleep. Isochronous full speed (USB sound cards) not ported.
- To trim: the kernel still has NFS, SCSI/ATA, TV and camera media, unused network vendors.

## Small system from the card (2026-12-28, QEMU: `run74.sh`, results per case)
Flash with the Flip's U-Boot, logo and `dispout`, Linux 7.4 with the Flip's dtb, ext4 root on partition 2 (busybox): both CPUs, FAT write and
read back, zram swap, overlayfs, `fb0` 752x560, a key, battery (80 %, charging), power off all pass. 113 MB total, 98 MB free after the start.
- The picture must be drawn rotated by 180 degrees (panel upside down, as on the other Minis).
- Power off goes through the AXP on i2c with interrupts off: `i2c-msc313e` got `xfer_atomic` (polling) and a shutdown callback that keeps the bus on.
- AXP223 with no known interrupt line: 7.4 registers only the regulators; added a cell list with ADC and battery.

## Automatic start from the card (way c, QEMU: `autotest.sh`)
`install.img` run once with the charger sets `bootcmd` = `run nuubos; run stock`: `nuubos` = fatload + bootm, `stock` = the original command (to be read
from the console, here a stand-in). `mkinstall.py` writes it, with the panel power sequence and `clk_ignore_unused`.
This U-Boot has no `if`/`then` ("Unknown command 'if'"): commands in a row only, and `mw 22000000 0` before `fatload` so that an old kernel left in memory cannot start without the card.
Then no charger or key is needed. Passed: start with our card (flash identical afterwards); no card -> original start;
kernel cut short on the card -> original start; `restore.img` -> original `bootcmd` back. Only the 4 KB of the environment change, CRC good.
The write lasts tens of ms, two saves in one install (the update check and ours): never without the charger.
Correction: before this the QEMU model wrote garbage to the flash (no BDMA to the flash sequencer, "Wait for BDMA Done fails"), so the table above proves
where U-Boot writes, not what. Fixed in our copy (`hw/ssi/mstar_fsp.c`, `hw/dma/mstar_bdma.c`).

## Official firmware 202611292307 (package "261130 Firmware", 2026-11-30, from Miyoo's site), compared with 202510011046
- Kernel: the same code. Unpacked, 77 bytes differ (date and build number, #1338). rootfs, partitions, panel data and start command unchanged.
- MainUI, keymon, SDL, mi_sys rebuilt; `main` waits about 1 s less at the start.
- **U-Boot changed.** After the check of `miyoo285_fw.img` (same code, still first) and before `bootcmd`: AXP register 0 says external power usable
  (& 0x50) -> prints "power plugged in and won't turn on" and writes 0x88 to AXP 0x32 = power off, power key held or not. The aim: plugging the charger in no longer starts the console.
- For us: way (b) (script on the card, charger) and the installation still work; way (c) does not start with the charger in, and a reboot while charging becomes a power off
  (ways out: kexec for our own reboots). With the 2025 U-Boot none of this happens: **do not update a console that has 202510011046**.
- `autotest26.sh` passes with the new U-Boot, but the model ignores the write to AXP 0x32: the power off is read from the code, not seen.
- The stock `bootcmd` powers and resets the panel (GPIO 73, 85, `bootlogo`, 8, 4) before `bootm`: our `nuubos` command must do the same, the model starts without it.

## Official system in QEMU (2026-12-28, `~/nuubos-diag/miniflip`: stockrun.sh, srun.sh; window on the PC: window.sh stock|menu|trial|nuubos)
- The full official 2025 flash starts, lights the 752x560 screen, mounts the card and runs our scripts. Its menu (MainUI, from `miyoo285/` on the card) stays on LOADING in QEMU; cause not found, no use to us.
- Stock `bootcmd`: `gpio output 73 1;sleepms 50;gpio output 73 0;sleepms 150;gpio output 73 1;sleepms 200;gpio output 85 1; bootlogo 0 0 0 0 0; mw 1f001cc0 11; gpio out 8 0; sf probe 0;sf read 0x22000000 ${sf_kernel_start} ${sf_kernel_size}; gpio out 8 1; sleepms 1000; gpio output 4 1; bootm 0x22000000`. To do: use it as `stock` in mkinstall.py, then run autotest.sh and autotest26.sh again.
- Stock `/etc/fw_env.config` = `/dev/mtd0 0x5F000 0x1000 0x1000`: confirms place and size of the environment. No stock script writes it.
- Stock kernel: no kexec, no /proc/kallsyms, no config.gz, no CPU hotplug.

## First day script (`firstday/.tmp_update`, goes on the card; passes in QEMU)
Never writes the internal flash. Leaves in `nuubos-check/` on the card: system information, the flash read twice (compared), U-Boot recognised by sha256 (first 0x5f000 bytes), environment checksum, raw events of keys, lid and headphones, AXP registers at backlight 100/50/4/0, then the stock system's use every 10 s for 3 h: the terms of comparison for battery. In QEMU the copy is identical to the flash image.

## Trial start (`trial/`: mod/ = module nbjump, card/ = what goes on the card; passes in QEMU)
- `insmod nbjump.ko image= cmdline= wdt=` loads and checks the zImage with its device tree; the jump comes at the next `reboot -f`, in a syscore shutdown, when the stock drivers have closed their devices. Only exported functions.
- The second core goes back to what the boot ROM does: waits in the on-chip SRAM (0xa000e000) for magic and address at 0x1f204000; our kernel then starts it as usual. Without this it would run in memory that the new kernel overwrites.
- Built against the public vendor tree with KALLSYMS off: `struct module` has the same size (0x1c0) and offsets as the official modules, same vermagic.
- Before the jump the stock clock limit goes to 1000 MHz: our kernel may set 0.90 V before it changes the clock.
- Result from the official system: 7.4 with both cores (SVC mode, not HYP), all nine checks of the small system pass, flash unchanged. The watchdog is set to 120 s before the jump; its reset is not tested.
- Not provable in QEMU: real caches, DMA still running from the vendor's modules, the on-chip SRAM of the real chip (the module checks that it keeps what is written), the panel left on by stock.
- One try each time: the script moves its folder to `nuubos/tmp_update`; copy it back as `.tmp_update` to try again. Log in `nuubos/trial.log`.
- Vendor `arch/arm/mach-sstar/infinity2m/sram.S` has the SoC's own suspend sequence: starting point for real suspend.

## Not usable
- Zetarancio/zlyme is for the Miyoo Flip (RK3566), another console: no drivers for us. The Mini Flip has no Bluetooth.
