# Miyoo Mini Flip (SigmaStar SSD202D): port notes

Sources in `tools/miniflip` (work area `~/nuubos-diag/miniflip`). Branch `miniflip`, worktree `../nuubOS-miniflip`, from beacon `68dfcbf` (2026-12-28). No console here yet: everything
below comes from sources and other people's notes. "Plus" = seen on the Mini Plus, to be checked on the Flip.

## Decisions (user, 2026-12-28)
- The Mini Flip first; the Mini Plus after it, as a beta (2026-12-29, see "Mini Plus"). The kernel is the same version as the H700 one (7.4 today), moved together; 6.5 is only for the first tests.
- Mainline kernel is the goal. Miyoo's kernel (4.9.84) is the springboard and the term of comparison, not the end.
- No serial adapter. Nothing written to the internal flash.
- **Start from the card through the stock system is the way for the Flip and the Plus** (2026-12-29): stock runs our script, `nbjump` jumps to our kernel, at every power on. The 4 KB environment write (way c) stays as an option the user can turn on for a faster start, never the default (user, 2026-12-29).
  To do for it: start at every power on instead of one try, with a guard that goes back to stock after a failed start; shortest time in stock (measure on the console); our own restarts without passing through stock (kexec from our kernel); stock must not show its menu or messages in between.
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

## Hiding what a console does not have (user, 2026-12-29: agreed; on beacon after RC1, tested in 1.1 RC2)
- One list of capabilities made at start by one system service from the device tree (Bluetooth, HDMI, sticks, lights, lid, vibration, second card, GPU); Settings, Quick Menu, first setup, hotkeys and emulators read it. Never a check on the console's name.
- "Not there" is not "does not answer now": the list says what the console should have, so a Bluetooth that fails stays visible, with its error.
- Already so: lights page (`lighting_supported`), audio outputs (`audiod`), Wi-Fi and Bluetooth rows of the Quick Menu. A hidden row leaves no gap and the cursor skips it.
- To check on the PC with ui-shot and a simulated Flip.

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
  Its supplies dldo1/dldo2 go off with Wi-Fi: `/usr/lib/nuubos/wifi-power on|off` (platform overlay) unbinds the port and its PHY; wifid calls it if it exists and then a missing wlan0 means "off", not "unavailable". Passes in QEMU with a disk on that port; not tried with the real chip. Isochronous full speed (USB sound cards) not ported.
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

## First start of our kernel without a serial port (`giorno/`, 2026-12-29; passes in QEMU)
The console has no serial port, so the small system must speak on the screen: `test=giorno` (`giorno.sh`, helper `prove.c`) tells the user what to do and writes `prova/` on the card: system, card, picture, backlight, sound, headphones, vibration, every key against the expected one, USB Wi-Fi, sleep by lid (twice) and power key, card again. A step that hangs is skipped at the next start. At the end the same card goes on to the sleep measurements (`misure.sh`) at the next power on. `fbcon=rotate:2,font:TER16x32`: 8x16 letters would be about 1 mm high. `giorno/mkday.sh` makes the two cards' contents, `primo-giorno/PRIMO-GIORNO.md` is the user's guide (Italian, on the PC only). All tests in one go: `all.sh`.

## Trial start (`trial/`: mod/ = module nbjump, card/ = what goes on the card; passes in QEMU)
- `insmod nbjump.ko image= cmdline= wdt=` loads and checks the zImage with its device tree; the jump comes at the next `reboot -f`, in a syscore shutdown, when the stock drivers have closed their devices. Only exported functions.
- The second core goes back to what the boot ROM does: waits in the on-chip SRAM (0xa000e000) for magic and address at 0x1f204000; our kernel then starts it as usual. Without this it would run in memory that the new kernel overwrites.
- Built against the public vendor tree with KALLSYMS off: `struct module` has the same size (0x1c0) and offsets as the official modules, same vermagic.
- Before the jump the stock clock limit goes to 1000 MHz: our kernel may set 0.90 V before it changes the clock.
- Result from the official system: 7.4 with both cores (SVC mode, not HYP), all nine checks of the small system pass, flash unchanged. The watchdog is set to 120 s before the jump; its reset is not tested.
- Not provable in QEMU: real caches, DMA still running from the vendor's modules, the on-chip SRAM of the real chip (the module checks that it keeps what is written), the panel left on by stock.
- One try each time: the script moves its folder to `nuubos/tmp_update`; copy it back as `.tmp_update` to try again. Log in `nuubos/trial.log`.
- Vendor `arch/arm/mach-sstar/infinity2m/sram.S` has the SoC's own suspend sequence: starting point for real suspend.

## Start from the card at every power on (`boot/`, replaces the trial start; written 2026-12-29)
- The stock `main` (Flip 2025 and 2026, Plus 2023) loads every `boot/*.ko` of the card right after mounting it, before its clock, sound and menu. `boot/nuubos.ko` only runs `nuubos/start.sh` and never stays loaded: when the script comes back, stock goes on by itself. No `.tmp_update`, so nothing to move at each start.
- `start.sh` goes back to stock when: MENU is held (pad 12), the last two starts failed, the screen named in U-Boot's environment (`dispout`) is neither the Flip's nor the Plus's, or no system is accepted by `nbjump`. It writes `nuubos/tries` before the jump and nuubOS deletes it once Home is up; after two failures it is deleted, so the next power on tries again.
- Sources: `usr/share/nuubos/card/nuubos` in the platform's overlay (`start.sh`, `slot.sh`, `cmdline`); `package/nuubos/nuubos-kexec` (restart, host test `tests/card-start.sh` for all of it).
- Card: p1 = NUUBOS_BOOT (FAT32: `boot/nuubos.ko`, `nuubos/`, `nuubos.cfg`, `nuubos-slot.cfg`), p2 = system slot A, the rest as on the H700 (`platform-partitions.sh`): stock mounts p1.
- A/B updates as on the H700, same `nuubos-slot.cfg` and the same code in `nuubos-update-apply`: `slot.sh` does what the H700's `bootcmd` does (a trial start spends one of its 3 tries, then back to the good slot; the trial does not touch `nuubos/tries`). Stock cannot read ext4, so each slot's zImage and device trees are also on p1, `nuubos/a` and `nuubos/b`; both consoles' device trees are there and the right one goes behind the zImage at the start.
- nuubOS's side is one optional program, `/usr/lib/nuubos/platform-boot`; the H700 has none and nothing changes there. `confirm` (nuubUI ready): deletes `tries`, brings the card's start files up to date from `/usr/share/nuubos/card`. `up`: the same in safe mode, without files. `slot DIR S` (update installed): that slot's kernel to p1; not written = the update is not tried. `load` + `go` (rcK, Restart): next kernel by kexec; when it cannot, a normal reset through stock.
- Restart without stock: `CONFIG_KEXEC`, `nuubos-kexec IMAGE CMDLINE` then `nuubos-kexec go` (static, no kexec-tools). The second core cannot stay in the usual parking code, which comes back into the old kernel: before a kexec it leaves with MMU and coherency off and waits in the SRAM like the boot ROM (`ssd20xd_rom_wait`). The DRM driver got a shutdown, or the display would read on in the next kernel's memory. Clock limited to 1 GHz first, as for the first jump.
- Watchdog over a kexec (2026-12-29): the first jump arms it (120 s), but the kernel's watchdog core stops it before a restart, so an updated system that hung before its watchdog driver was up would have stayed there. The driver's `shutdown` arms it again for 120 s when `kexec_in_progress` (patch 0012). A kernel that panics restarts by itself (`panic=10`, `syscon-reboot`: 0x79 to `pmsleep`+0xb8, the same write as the vendor's kernel); the QEMU model did not have that register and stopped at "Unable to restart system": added.
- Tried in QEMU 2026-12-30: kexec with `initcall_blacklist=msc313e_wdt_driver_init` (nobody feeds it): reset after 121 s, then U-Boot, stock, nuubOS again. Sleep series on an idle PC: lid with a game 20 of 20, power key with a game 15 of 15 (with three machines running at once 2 of 10 presses were lost).
- MENU is read from the chip's register (`devmem 0x1f207830`, bit 0): the stock key driver holds the pad and sysfs refuses the export, so the first version never saw it (found 2026-12-29 in QEMU). `start.log` says what was read.
- Tests: `boot/mk.sh`, `boot/test.sh start|cut|menu|guard|day`; all pass on 2026-12-29 (a cut kernel, two failed starts and MENU go back to stock, flash unchanged; restart by kexec). `day` = the first-day card as it is.
- Image: `genimage.cfg` (p1 64 MiB), filled by `post-image.sh` from `/usr/share/nuubos/card` and the target's kernel; not built yet. The two modules are built against the vendor 4.9 tree, too heavy for our build: the `.ko` are in the overlay ready made, their source in `modules/`. The commands of the start files: package `nuubos-card-busybox` (static, 616 KB, 12 commands, the system's busybox source; never through Buildroot yet).

## nuubOS on it: what is ready, what is missing (2026-12-29, read in the sources, never built)
- `board/nuubos/platform/ssd202d`: processor, kernel, clocks (`platform.conf`, not measured), and `without.config` = what the common product asks for and this console cannot do (3D GPU, 64 bit, Bluetooth, Java), read last by `scripts/defconfig.sh`. The H700's defconfig stays the same byte for byte. `linux.config` = the configuration tried in QEMU plus what nuubOS asks for (as the H700's), minus hardware the console has not; that sum is not built yet. Missing: `patches/linux/ssd202d`; never through Kconfig yet, something may select an option back (audio, media).
- The SSD202D has no 3D GPU, only a 2D engine. nuubUI already draws by CPU to KMS, `gamewl.c` already takes CPU pictures, RetroArch already has a driver without a GPU (patch 0020). So the emulation service no longer needs EGL/GLES; it leaves out what does (PPSSPP, Flycast, N64, Saturn), and MAME current and J2ME off 64 bit.
- **One plane or two: screen.c asks the display's driver** (`aim()`, at the start and at every change of display), never the console's name. An overlay that reads ARGB8888 = the menu's layer has its own plane (H700). None = `flat` (the Flip: its only ARGB8888 plane is the primary, gop1; gop0 is a cursor of 16 colour levels, the mop planes are NV12): the CPU blends the menu, notifications and HUD into a copy of the picture below (`screenflat.c`).
  - With no menu open nothing changes: Home and games go straight to the display, no copy, no memory. The copy's memory (3 x 1.7 MB) is taken at the first menu and given back when it rests.
  - Only what changes is drawn again: where the menu was or is, over a cached copy of the picture. A game moving under a notification costs a whole copy at each frame: to be measured; the 2D engine could do it.
  - The copy also scales (nearest) and turns 16 into 32 bit what the plane cannot show.
  - Test: `nuubos-quick-menu/tests/plug.sh`, case `flat` (pixels checked); the H700 cases are unchanged. Not run on the Flip's driver yet.
- Kernel driver of the plane (`mstar_gop.c`): it left a plane lit when taken off the screen, had no XRGB8888 (Home's format), said yes to scaling it does not do, ignored which part of the picture was asked for. To check on a console: that its per-pixel alpha is really ignored (the vendor sets a constant 255), or Home may come out transparent.
- To measure as soon as it builds: RAM with PipeWire and Home (98 MB free after the start of the small system).

## First Buildroot build (2026-12-29, done)
- `NUUBOS_PLATFORM=ssd202d ./scripts/compile.sh -k` in the usual Docker command, in this worktree's own `output/ssd202d`. `-k`: goes on with what does not depend on a failed package.
- Fixed in shared files, the H700 asks for the same as before: headers' series 7.2 instead of 7.1 (a from-scratch H700 build stopped there too); Mesa, SDL2 Wayland and BlueZ only with a GPU or Bluetooth; libvpx for armv7; `gameturn.c` without EGL headers.
- Downloads that were 64 bit only: Tailscale (`arm`); emulators from the libretro buildbot (its armhf and armv7 builds stopped in November 2020: "Get More Emulators" and RetroArch's own downloader are not offered on 32 bit). `core-check.h` read 64-bit ELF files only.
- Casting (user, 2026-12-29): not in the first nightly for the Flip, the menu entry is hidden there. Then two things: (1) Google Cast for light systems only, by encoding the game's own small picture (GBA 240x160) in VP8 and letting the TV enlarge it, after measuring it on the console; (2) photos, music and video files sent to the TV, for every console, with the 1.2 work on the system apps. Not planned: the picture in a browser. No Miracast: Cisco's 32-bit OpenH264 has the soft-float ABI, our glibc refuses to load it.
- Open: `BR2_TIME_BITS_64` is off, so 32-bit programs' clock ends in 2038. Turning it on rebuilds every target package: at the next Buildroot version.
- **H700 physical addresses in shared code** (found when `boot-stages.c` did not build, 2026-12-29): `nuubos-boot-stages`, `-dram-blob`, `-dram-mark` are built only with TF-A; the register that `nuubos-suspend` writes at each sleep is `RESUME_MODE_REG` in the H700's `platform.conf`. On another chip those addresses are something else.
- HyperSleep and Fast Startup are done by the H700's own boot firmware: `HAS_HYPERSLEEP=1`, `HAS_FASTSTART=1` in its `platform.conf`; elsewhere Settings does not show them. The web interface too.
- **First start of the full image in QEMU** (kernel started directly): splash, first setup, Home, library, a NES game with sound service and menu. RAM of 111 MB: Home 42-53 MB used, NES game 70 MB (RetroArch 37 MB), 35 MB left.
- Found with it: power profiles were never applied without a GPU or a zone called `cpu-thermal` (here `cpu0-thermal`): `power.sh`, `nuubos-power-mode`, `systemd.c`. No `THERMAL_K_PO` in `platform.conf` = the kernel's own governor stays.
- Before the choice in the first setup, B (bottom) confirms, as on the H700. In QEMU a card needs 8 GB (two 2 GB slots), and its first format takes four minutes because the model writes every erased block. The model ignores the AXP's power off, so the clock's fallback (`rtc-ssd20xd-rtcpwc`) runs there: it slept in atomic context, fixed.
- **Sleep in the full system** (QEMU): "Sleep After" put it to sleep by itself with the RAM in self refresh, the power key woke it; closing the lid put it to sleep, opening it woke it (`lifecycle.last_wake=lid`). Home came back, music too.
- HyperSleep must never be used here: after a long time with the lid closed it leaves the lid out of the wake sources. `systemd.c` reads `hypersleep=0` from the capabilities and then only uses the quick sleep (`tests/sleep-mode.sh`).
- Without a GPU RetroArch's menu is rgui: its letters for Asian languages are installed only there (without them a warning over each game).
- **CPU clock** (found with the full start, 2026-12-29): cpufreq did not start. The mainline PLL driver ignores the post divider (0x1f206464), which the vendor sets to 4 below 800 MHz: started from the stock system the CPU could have run at half the speed asked for. `sstar,ssd20xd-cpupll` does it as the vendor's `ms_complex_clk.c`; 400 to 1200 MHz checked in QEMU by the registers, on a console still to be measured.
- `sched_clock` was the chip's 32-bit timer, whose time jumped back and forth: now the ARM counter (56 bit).
- **The real way works in QEMU** (`full/runstock.sh`): stock flash, U-Boot, stock system, our card, Home; flash unchanged, lid sleep and wake there too. Seen running: NES, SNES, GBA, Mega Drive, PlayStation (240p suite without a BIOS; 22 MB of RAM left, the least).
- `HAS_CAST=0` in `platform.conf`: `nuubos-castd` does not start, so its rows are not there.
- Off on the Mini Flip, no emulator (`/run/nuubos/systems-off`): N64, DS, 3DS, Saturn, Dreamcast, Atomiswave, Naomi, PSP, J2ME, Ports and the 13 MAME-only computers and handhelds.
- RetroArch read its whole OSD font into memory: 20 MB with Japanese, Korean or Chinese (Noto Sans CJK), 62 MB against 37 with English. FreeType maps it now (`retroarch/0022`).
- On-demand start of tsd, ztd and syncd is not worth it: about 2 MB of their own for the three, 4-5 MB with their libraries (measured 2026-12-29).
- **The card's busybox runs on the stock kernel 4.9, our glibc is built for a newer one** (2026-12-29): `clock_gettime64` and `statx` do not exist there and glibc has no way back. Now and then malloc's start looped for ever (no random number ready yet), so the console stayed in the stock system; `cp`, `mv` and `rm` always failed, so an update's system would never have been tried. `nuubos-card-busybox/old-kernel.c` gives both calls; `tests/old-kernel.py` reads the built program for calls newer than 4.9. Any other program of ours that runs before our kernel has the same problem.
- Power cut while an update is written: the old system starts, nothing pending. Asleep while it is written: it goes on afterwards.
- To put files on the test card: shut down cleanly and `e2fsck` first, or the journal undoes what `debugfs` wrote.
- card-busybox: busybox's oldconfig keeps the first value of an option, not the last.
- PCSX ReARMed and PicoDrive have their 32-bit ARM recompilers (checked in the built files).
- **No Nintendo DS**: melonDS has recompilers for 64 bit only, so it is not built. The stock system and the other firmwares use DraStic, closed source: not in our image; whether a user's own copy could be run is open.

## The 2D engine (GE; written 2026-12-29, not tried on a console)
- There is no 3D GPU, but the 2D engine copies and stretches (RGB565, X/ARGB8888) through `/dev/mstar-ge`, buffers as dma-buf. Use: a game's small picture, alone on the display, goes to the panel's size without the CPU (`engine2d.c`, called by `by_engine()` in `screenflat.c`). With the menu over it, or when the engine refuses, the CPU as before.
- On only with `DISPLAY_2D_ENGINE=1` in `platform.conf`; 0 until day one has shown that it is faster and the picture is right. `getest` (step `disegno-2d` of the measuring script) times CPU and engine, compares every pixel and leaves both pictures on the card. Whether the engine filters or takes the nearest pixel is not known: "same" may be low and the picture still good.
- Limits: at most 2:1 smaller (the step has one bit before the point), upright only. Blending (the menu over the picture) is in the registers (`REG_BLENDFLAGS`, `abl`) but not enabled in the driver: only with a real console to compare with.
- Driver fixes of ours: every error path of the queue ioctl gave nothing back (buffers, memory), a failed job stayed in the queue after being freed, coordinates were not checked against the buffers, sizes in a stretch were one pixel short, buffers in several pieces were accepted, runtime PM in the interrupt. A timeout is 1 s and takes its jobs out of the queue.
- QEMU: only flipped blits were modelled; now also those from the top left and the stretch (nearest pixel).

## Not usable
- Zetarancio/zlyme is for the Miyoo Flip (RK3566), another console: no drivers for us. The Mini Flip has no Bluetooth.

## Mini Plus, from its official image (2026-12-29, "0628 Firmware", 202306282128, the only one on Miyoo's site)
Decision (user, 2026-12-29): no Plus here, so it is developed in QEMU only and comes out as a beta, after the Flip. Proposed: the first beta starts from the card only (trial start); no flash write until testers confirm it. `~/nuubos-diag/miniflip/firmware-354`, `mknor354.py`, `stock354/`.
- Device tree of the stock kernel: same as the Flip's, less the lid sensor. Same flash layout, `bootcmd` (only `sleepms 200` missing), boot arguments, modules' ABI (4.9.84, same vermagic and `struct module`).
- Different: id 354 (`miyoo354_fw.img`, `/mnt/SDCARD/miyoo354`), 640x480, `dispout=K101_IM2BVL`, U-Boot of 2023-06-28, no `sdldisplay` (the first-day script cannot show its screens), stock `main` does not raise GPIO 44 (the Flip's amplifier).
- **Amplifier and headphones: no vendor software touches them on the Plus** (searched 2026-12-29: MainUI, keymon, audioserver, `main`, `mhal.ko`). The only GPIO written is 48, the motor; the audio driver's `amp-gpio` (15) is a leftover, replaced by "unknown pad" and never requested because the pad table has no amplifier entry. So the jack very probably switches the speaker by itself and the amplifier is always on: nothing to describe in the device tree; to be confirmed by a tester (speaker silent with headphones in, idle consumption).
- Vibration as on the Flip: GPIO 48 low, dldo4 at 3.3 V (`axp_test` is the same file, byte for byte). Now in the Plus device tree.
- QEMU: the official Plus system starts, runs our `runtime.sh`, the same `nbjump.ko` jumps to our 7.4 with the Plus device tree: checks pass (640x480 screen, USB, button), flash unchanged. The small system skips the amplifier check there.
- nuubOS on the Plus in QEMU (`PLUS=1 run.sh`, 2026-12-30): first setup done, screens right at 640x480, Tekken 3 runs (33 MB available), power key sleep 8/8 in the Home and 8/8 in the game.
- Unknown without a console: panel variants, consumption, heat, sound, suspend; whether the first-day script recognises its U-Boot (sha256 to be added).

## Sleep and wake up (2026-12-29; works in QEMU, not tried on a console)
- Killer feature for the user: a real deep sleep that the lid ends. Reported on other firmwares: closed for a while it powers off, and the lid does not turn it on again.
- Pads of this chip in the always-on (PM) part: 58 SD card detect, 59 IRIN, 69 and 70 (PM_LED0/1), 71-74 (SAR). On the Flip: 69 = Down, 70 = Left, **71 = power key**; 72 and 73 are outputs. The lid is on 35 (TTL16), in the normal part: the number is the physical pad, not a choice of Miyoo's kernel.
- So the power key can probably wake from the deepest sleep; the lid only if it is also wired to 59, 74 or the AXP223. The first-day script now records those with the lid (`lid.txt`: `pm` = 58 59 74, `axp` = interrupt registers 48-4c); this part is not yet run in QEMU.

Done in the 7.4 kernel (`arch/arm/mach-mstar/pm-ssd20xd.c`, `suspend-ssd20xd.S`), test `sleep74.sh freeze|mem`:
- `echo mem > /sys/power/state`: second core parked in the on-chip SRAM, DRAM in self refresh, first core in WFI from the SRAM **with its power on**. So every interrupt wakes it, the lid's included, although its pad is not in the always-on domain. The way of the MSC313 code (core off, boot ROM resumes) would leave the lid out, so `msc313_pm_init()` is skipped on this chip.
- **The core cannot be powered off in sleep on this chip** (checked 2026-12-29, the user asked for it). The vendor's `mem` ends by raising PM_GPIO4, which should drive an outside switch of the core supply: the SSD202D has no such pad (`infinity2m/gpio.h`), and the Flip's IPL has no trace of a resume (no resume address register, no string), so a wake up would be a cold boot. Hence also no "look at the lid every second". Not excluded: the AXP223 cutting the core's supply, if it feeds it; only the console can tell, and the IPL problem stays.
- Instead, everything around the core goes off, in steps: `pm_ssd20xd.sleep_level` (also in `/sys/module/pm_ssd20xd/parameters/`): 0 = DRAM in self refresh, 1 = also pads and analog part of the DRAM interface (vendor's values), 2 = also the DRAM's PLL (0x1f206204 bit 8; 1.3 ms to come back). Default 0 until tried on a console: the vendor trains the DRAM again after this, we put the old values back. The core sleeps at 400 MHz / 0.90 V (`opp-suspend`), its clock stopped by WFI.
- Not done: CPU PLL off (0x1f206444 bit 8, needs the core on the crystal first; how is not known), MPLL (it probably clocks the GPI controller that sees the lid).
- To measure on a console: each level for some hours, AXP battery voltage and percentage before and after. For very long sleeps: save the game and power off (HyperSleep in Beacon); then only the power key starts it.
- Wake up: lid = GPI line 20, both edges, own `gpio-keys` node; power key = SAR pad 0, `INT_FIQ_SAR_GPIO_0` (fiq 24), property `mstar,wakeup-pad` in the SAR node (it stays a polled key while awake). `/sys/power/pm_wakeup_irq` tells who did it.
- A key pressed while it is falling asleep comes before the core watches the wake interrupts: the handler must call `pm_wakeup_hard_event()`, or the press is lost and the key stays disabled for the whole sleep.
- QEMU: self refresh = the DRAM reads as garbage and is checked for writes at the end (0 bytes). Unmapping it instead also empties the TLB, which the real core keeps, and gives false aborts. Pads must keep their level over a device reset. F12 = power key.
- Results: lid twice and power key, `freeze` and `mem`, started directly and through the stock kernel (`trial/`): all pass, card readable afterwards. What QEMU cannot show: consumption, whether the real DRAM comes back, refresh timing.
- **A lid opened while falling asleep was lost** (found 2026-12-29 in QEMU; by the code also possible on the H700 clamshells with the lid sleep): the kernel sees the edge before it arms the wake interrupts and sleeps on, lid open. Common fix: `run_suspend()` in systemd.c reads `/sys/power/wakeup_count`, then the lid, and `nuubos-suspend` gives the count back before `mem`; the kernel then refuses (EBUSY/EINVAL), which counts as a wake, not as "suspend-failed" (that would leave a closed console awake). Host test `nuubos-system/tests/suspend-race.sh`; not tried on an H700 clamshell.
- Devices in sleep: the DRM, SD, audio, USB PHY drivers now have suspend/resume (they had none); the Plus's Wi-Fi rails go off with its USB port. `blocks_ssd20xd.off=<mask>` at boot for blocks never used (1 ethernet, 2 hdmi, 4 vga, 8 sata, 0x10 usb0, 0x20 usb2), `blocks_ssd20xd.sleep=<mask>` in sleep (1 dsi, 2 lpll, 4 audio, 8 clocks of display, video decoder, JPEG, crypto that no driver stops). Vendor's values (`mstar_analog_ip_powerdown()`), the clocks are ours. Default 0 until measured on a console.
- Clock alarm (`rtc-msc313`, IRQ 44): wakes the console after a set time. Needed for the measurements and later for "after N hours closed: save and power off". Two bugs of the driver fixed: the second interrupt got the wrong data pointer (crash when the alarm fires in sleep), the ordinary interrupt was not a wake source. QEMU had no such clock: `hw/rtc/mstar_rtc.c`. Which of the two interrupts a real chip raises is not known.
- Measuring script (`rootfs/misure.sh`, kernel argument `test=measure`, `fast` = short times; QEMU test `meas74.sh`): alone, 20 short sleeps for each level and block with the RAM checked, then an hour asleep for each level, results in `misure/` on the card. A step that hangs the console is skipped at the next start. Consumption = AXP223 registers E2/E3, taken as a charge counter of 1.456 mAh a step: from the AXP288, **to be confirmed on the console**; raw registers and voltage are kept too.
- Keys with the lid closed (`nuubos-input/src/inputd.c`, `tests/lid.sh`; also right for the H700 clamshells): those of the console's own pad are dropped, except power, volume and the START of the wake guard; what was held when it closed is let go. Other controllers go on. The device tree must name the nodes `gpio-keys-gamepad` (that name makes it the built-in pad), `gpio-keys-volume`, `gpio-keys-lid`, with the H700's BTN_* codes.
- The clock alarm of `nuubos-suspend` accepts `msc313` as well as `sun6i`. HyperSleep's second, deeper stage has no meaning here (one sleep level): for the capabilities list.
- Faster screen: `panel_miyoo_mini_flip.quick_wake=1` (also writable in `/sys/module`) wakes the panel without a reset, 0.23 s instead of 0.83 s in QEMU, measured from the console script; it falls back to the full way. Off until looked at on a console (`misure.sh`, step `schermo-veloce`).
- Charger as a wake source: **the pad of the AXP223's interrupt line is not known**, and the stock system does not use it. The first-day script finds it: at each plug or unplug it reads all pads (normal, PM, SAR) with the interrupt waiting and again once cleared, differences in `charger-irq.txt`. Then: interrupt and `wakeup-source` in the device tree. If no pad moves, the line is not connected and the charger cannot wake it.
- Left: harmless "IRQ59: set affinity failed" at each sleep (the GPI controller has no affinity).

## What people report on Mini Flip and Plus (web, 2026-12-29), and what we do about it
- **No real sleep.** Allium's author (issue 58): the device "does not support a low-power suspend/sleep mode", RetroArch is stopped, the screen off, power off after 5 minutes. Onion's keymon does the same (SIGSTOP). One Flip review: 50 % to 6 % in standby, warm. -> suspend to RAM.
- Lid: unreliable on Onion builds (no wake while charging, keys wake it closed, sensor bounces: kelsin/Onion PR 1). -> debounce, ignore keys while closed, wake on the charger too.
- Screen still faintly lit in sleep (Allium 58, 166, PR 183: brightness 0 was duty 3). -> PWM off, panel off.
- Battery 2-4 h on the Flip (reviews, estimates). -> clocks and voltages, idle menu, Wi-Fi off when unused.
- Heat in menus: Onion menus keep a core at 100 % (coorasse/Onion README). -> our Home at rest.
- **Buzz from the speaker** (Allium 154): backlight PWM at 800; 17000 (Hz) is much better. Our Flip device tree has 800 Hz (`<&pwm 0 1250000>`): change to about 58800 ns, listen on the console. Pop when closing or powering off.
- USB-C headphones: the speaker stays on in some firmwares (Allium 111, fixed). Only the supplied analog adapter works, normal USB-C ones cannot. Our jack detection covers it.
- Wi-Fi (Plus, Onion 1117): some networks not seen; one report blames 802.11b rates on the router. Hidden networks, special characters in passwords. -> test with the mainline driver.
- DraStic: freeze on resume after power off (Onion 1406, open since 2024). Clock wrong after power off on some models. Settings lost on a flat battery (coorasse).
- Not fixable: green LED wired to power (Allium 168), stiff shoulder buttons, no 3.5 mm jack, no Bluetooth.
- Bar set by RedOnion 4.6 (its own figures, Plus): menu in ~8 s, menu at rest ~1 % CPU.

## Direct network (netplay without a router)
- The Mini Flip's RTL8188FU can host it on paper: `rtl8xxxu` has `supports_ap` (up to 15 guests) and `MFP_CAPABLE` (needed for SAE). The filter modules (`iptable_filter`) are in this kernel too since 2026-12-30. Not tried: QEMU has no such radio. This kernel has no `CONFIG_MODULE_UNLOAD`: once closed, the filter stays loaded (about 70 KB) with its open table until a restart; wifid logs `iptable_filter still loaded`. To do on a console: host, join, both with an H700; leaving gives the home network back.

## Heavy games in 128 MB (QEMU, 2026-12-30; memory only, no speed)
- Tekken 3 (PCSX ReARMed): RetroArch 48 MB at most, 35 MB available. Street Fighter Alpha 3 (FBNeo, CPS2): starts, 82 MB in zram. Metal Slug (FBNeo): starts, 44 MB in zram, 29 MB available.
- Garou (FBNeo): not on the screen after 13 minutes. Cause: `NeoCMCDecrypt()` writes every word of the 64 MB of sprites to a scattered address, so with ~48 MB resident nearly each write is a page fault (4.2 million, LRU model on the PC). FBNeo patch 0001: each pair of ROMs in one pass, written in 16 MB windows; 50-100 thousand faults, output compared byte for byte (CMC42 and CMC50 tables, 16-80 MB). Windows only with <= 256 MB of RAM. The PCB sets (kof2k3pcb, svcpcb) still go 4 MB at a time.
- Checked with `tools/miniflip/coretest` (the ARM core run on the PC by a user-mode QEMU, no RetroArch, `LOWMEM=1` = the core sees 111 MB): Garou and KOF 98, first 700 pictures equal to the unpatched core's; Garou also with and without windows. In the emulated console Garou loads with ~100 thousand pages read back (290 thousand with windows alone) and gets to the green screen, the normal start of a Neo Geo; 114 MB in zram, 12 MB available. Speed: only a console can tell.
- What the others do (2026-12-30): Onion always enables a 128 MB swap file on the card (`runtime.sh`, `create_swap`). RedOnion 4.6.2 tester 5 (2026-12-27) "prepares the graphics in small pieces": 49 s -> 12 s on average for four of the largest games on a Mini+, exit 3.3 -> 0.5 s (their figures). The bar for ours, on a console; our swap is zram, no card writes.
- No game was killed for memory. Games come from an ext4 image written over slot b of a test card and bind-mounted (no root needed on the PC): `heavy.sh NAME ID TAG SECONDS`.

## Cores and display memory (2026-12-31, QEMU and the PC)
- One game per system with `tools/miniflip/coretest/grid.sh` (a list of `tag<TAB>core<TAB>game`, one core per line; picture, save state, `LOWMEM=1`): 55 games on 53 cores. All pictures right and all states right, except the two fixed here and: dosbox_pure (no state from its start menu, not looked into), retro8 (black, not looked into), the cores that want a BIOS the user must add.
- Twelve more for FBNeo the same day (five Capcom CPS1 and Konami, two early Namco, five Neo Geo up to 85 MB of files), core limited to 111 MB: pictures and states right.
- PicoDrive was not loaded: its ARM code has absolute relocations and glibc 2.44 refuses a library with an executable stack. Built with `-marm` and `-z noexecstack`: Mega Drive, Sega CD and 32X run; 32X in the whole system leaves 42 MB. Vectrex: a save state 8 bytes longer than it said (`long` is 32 bits here).
- **Home closed the game and started again** (Tekken 3, a few times in ten minutes): the display's buffers come from CMA, 16 MB, each at a multiple of 1 MB. When the screen changes hands Home (2), the menu (2), the game (3) and the mixed pictures (2) are there together: 9 x 1.6 MB + the console's 0.8. An allocation failed, the menu panicked and Home exited. Now 24 MB with `CMA_ALIGNMENT=2` (free for programs' own pages while the display does not need them), and neither ends for a failed allocation. To check: `cma_alloc_fail` in `/proc/vmstat`, `/run/nuubos/ui-crashes`.
- A release image writes no logs: `nuubos-systemctl set-diagnostics 3`; Home's own is still in `/proc/PID/fd/2`, what the kernel saw in `/state/diagnostics/errors.log`.
- With it (`tools/miniflip/full/lowmem.sh NAME state|switch|turns esc`, one emulated console each): 32X, Tekken 3, NES; saved, loaded, resumed; games opened and closed in turn: no allocation failed (20-65 of them each), no restart of Home, nothing killed. Available: Tekken 3 20-32 MB, 32X 39-46 MB, NES 47 MB, Home 50-60 MB. The Quick Menu opens over Tekken 3.
- Syncthing on, nothing to sync (no network in QEMU): 34 MB at rest, 8-11 MB resident once Tekken 3 runs, which keeps 30-35 MB available. With files on their way: not tried.
- Three emulated consoles at once on the PC are slow enough for `screen_menu()` to give up after its second: "the layer was not shown". It showed a fault: the menu's second buffer forgot what it had missed (fixed in kms.rs, `present()`).
- To look at on a console (seen in QEMU, `late2.sh`: what the screen shows second by second): between the closing screen and Home the game's last picture comes back for a moment (the closing screen goes before Home has drawn); Home's music goes to the next track every second or two (no sound card there?).
- The image for the first day has all this (built 2026-12-31 10:10, started through the stock system up to the first setup).
