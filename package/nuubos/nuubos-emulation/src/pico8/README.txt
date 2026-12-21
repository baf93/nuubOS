PICO-8 (bring your own copy)
============================

nuubOS does not ship PICO-8. If you own a PICO-8 licence, copy these two
files from your purchased PICO-8 download (Raspberry Pi 64-bit build)
into this folder:

  pico8_64
  pico8.dat

That is all: PICO-8 (native) becomes available for PICO-8 games in
Game Settings -> Emulator (per game or for the whole PICO-8 system), and
PICO-8 Splore appears in Applications and at the top of the PICO-8
system grid. FAKE-08 stays the default until these files are here.

The native engine has no save states and no RetroAchievements. Its
cartridge data (dget/dset) is stored with your PICO-8 saves. Carts
downloaded from Splore are added to your PICO-8 library when Splore
opens or closes, with the cartridge label as cover; files already in
the library are left alone.
