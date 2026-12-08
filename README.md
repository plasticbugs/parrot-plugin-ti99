# TI-99/4A

A Texas Instruments TI-99/4A on the ColecoVision. It runs TI BASIC, cartridges and disks from the card.

## Controls

- USB keyboard: the TI's keyboard. Alt is FCTN, Ctrl is CTRL and Caps Lock is ALPHA LOCK (on at the start)
- The arrow keys are FCTN E, S, D and X. Backspace is FCTN S, Esc is BACK, F10 is QUIT and F1 to F9 are FCTN 1 to 9
- Keys like ' [ ] and _ type what they show
- Controllers 1 and 2: joysticks 1 and 2. Either fire button fires
- Keypad: 0 to 9, # is ENTER and * is SPACE
- Hold the right fire button for more keys: 1 is Y, 2 is N, 0 is QUIT, # is REDO and * is BACK
- USB pads 1 and 2: joysticks 1 and 2. The bottom and right buttons fire, the left one is ENTER and the top one is SPACE
- On a pad, - is 1 and + is 2, L is REDO, R is BACK, ZL is Y and ZR is N
- RESET, or both fire buttons and * held for 2 seconds (Select and Start on a pad): back to the menu
- The disk menu: F12, Home on a pad, or 5 with the right fire button held. Pick a drive, then a disk from its folder, or NO DISK. Fire, A or Enter picks, and the right fire button, B or Esc goes back. The TI waits while it's open

## What it needs

- The TI's ROMs as /BIOS/ti99_4a.zip (MAME's set). The menu asks for it if it's missing. If you have 994aROM.bin and 994aGROM.bin instead, keep them together and pick 994aROM.bin when it asks.
- For disks, the ROM of TI's disk controller goes next to them in /BIOS: ti-disk.ctg (as ti99sim keeps it) or ti99_fdc.zip (MAME's set). Like the console's ROMs, it is TI's copyright and isn't included, so use your own copy. Without it, TI BASIC and cartridges work as before, and a disk says what's missing.
- Cartridges and disks go in /TI99. Press A on a .rpk or .ctg file, on any part of a .bin set (GAMEC.bin, GAMEG.bin and so on), or on a .dsk.
- Start it from the Plugins page for TI BASIC.
- Keyboards and pads need a powered USB hub between them and the cart.

There's no speech, cassette, SAMS memory or p-code card yet.

## Disks

DSK1 to DSK3 take .dsk files that are sector dumps: 90K, 180K or 360K (single or double sided, single or double density). Track dumps, like PC99's, aren't read.

Press A on a disk and it goes in DSK1. The rest of its set goes in DSK2 and DSK3: Game_2.dsk and Game_3.dsk next to Game_1.dsk, or TOSEC's "(Disk 2 of 3)". Then the cartridge it needs goes in:

- Game.rpk (or .ctg, or a .bin set) next to Game_1.dsk
- for TOSEC's [req. PHM 3026], a cartridge with PHM 3026 in its name, or one with that cartridge's usual name (Extended BASIC, Editor/Assembler, Adventure, Tunnels of Doom, Mini Memory and a few more). It's looked for in the disk's folder, in /TI99 and in the folders in /TI99
- for a disk with a LOAD program and no tag, Extended BASIC, which runs LOAD by itself

Then the keys are typed for you: past the title screen, the cartridge on the TI's menu, and then whatever the name asks for. That can be Editor/Assembler's option and file ([req. PHM 3055 option 3][DSK1.LASSO]), the Adventure module's data base ([DSK1.ADVENTURE]), Tunnels of Doom's quest, or OLD and RUN in TI BASIC ([OLD DSK1.CHECKBOOK]). Each key waits for its prompt on the screen. Press any key or button and it stops.

A cartridge opens with its own disks too: Game_1.dsk to Game_3.dsk next to Game.rpk go in DSK1 to DSK3.

What the TI writes to a disk goes back into its file on the card, in place, a sector each frame as it goes, and the rest when a disk is changed and on the way back to the menu. Files are never made, grown or renamed. A file that's read-only on the card is a write-protected disk.

## TOSEC's cartridges

TOSEC keeps each cartridge as a zip of its parts (.c, .d and .g files), and a big one as two or three zips ("Part 1 of 2"). On a Mac or PC, `tools/tosec2rpk.py` makes one .rpk from each:

```sh
python3 tools/tosec2rpk.py OUT_FOLDER "TOSEC/Command Modules"
```

The names stay TOSEC's, so a disk's [req. PHM nnnn] finds them. The plugin doesn't open zips, because .zip belongs to other plugins on the cart.

## Credits

- The TMS9900 and TMS9901 come from DS99/4a by Dave Bernazzani (wavemotion-dave). Thanks profusely, Dave. Free for non-commercial use: <https://github.com/wavemotion-dave/DS994a>
- Parts of its CPU core come from Classic99 by Mike Brent, used with his permission
- They came here through pico-994A, Frank Hoedemakers' port to the Raspberry Pi Pico: <https://github.com/PicoPlus-devel/pico-994A>
- The .ctg files are ti99sim's, by Marc Rousseau: <https://www.mrousseau.org/programs/ti99sim/>. The plugin's reader is its own code, written from the file format
- Parrot Cart SDK and libraries, by the Parrot Cart contributors, MIT: <https://github.com/plasticbugs/parrot-plugin-template>
- TinyUSB, by Ha Thach and contributors, MIT: <https://github.com/hathach/tinyusb>
- Raspberry Pi Pico SDK, BSD 3-Clause: <https://github.com/raspberrypi/pico-sdk>

TI-99/4A is a trademark of its owner. This plugin isn't made or approved by them.

## License

Free to copy and share, but not to sell, because of DS99/4a's terms. See LICENSE. Source: <https://github.com/plasticbugs/parrot-plugin-ti99>

## How it works

The TI's CPU runs on the cart. Its video chip, the TMS9918A, is the same chip the ColecoVision has, so nothing is drawn on the cart: the TI's video memory and registers are copied to the console's chip every frame (the kit's `lib/tms9918`). Its sound chip works like the console's SN76489 at the same pitches, so its writes go to the console's chip (`lib/ay2sn`).

A TI frame takes about 3 ms of the cart's 16.7 at 150 MHz, in TI BASIC and in a cartridge (`test/bench.c` with the kit's `tools/armcount`), so it runs at the TI's full 60 frames a second.

The disk controller (`src/tifdc.c`) is an FD1771 as TI's disk card wires it, written for this plugin. TI's own DSR runs on it, so disks behave as they do on a TI. TI's controller only knew single density, so for a 360K disk six words of the DSR's copy in RAM are changed, to let it count to 1440 sectors. A disk sits whole in the PSRAM while it's in a drive. A TI frame still takes about 3 ms while the DSR reads a disk.

Typed keys wait in a short queue, and each one stays down until the TI has scanned the keyboard. The TI has no keyboard buffer, so without this, keys typed while TI BASIC is busy would be lost.

The .rpk boards are set up the way DS99/4a sets them up. `standard`, `paged`, `paged378` and `minimem` are tested, and so are .bin sets with C, D, 8 and 9 files (9 is inverted). The four `mbx` games in TOSEC's set show a blank screen. `paged12k`, `paged16k`, `paged377`, `paged379i`, `pagedcru`, `super` and `gromemu` aren't tested yet, and `paged7` (TI-Calc) doesn't work. A .ctg's banks switch the way ti99sim switches them, by a write to >6000 + 2n, up to 64 banks (512K). Up to 64K of ROM stays in the RP2350's RAM. Bigger ones, up to 4 MB, go in the PSRAM.

## Building

```sh
cmake -B build -G Ninja -DPICO_SDK_PATH=$HOME/pico-sdk
ninja -C build                      # build/TI99.CVP
```

## Testing

```sh
TI99_BIOS=/path/to/ti99_4a.zip TI99_DISK_ROM=/path/to/ti-disk.ctg test/run.sh ti99 ti99-cart ti99-usb ti99-nobios ti99-ctg ti99-disk
```

The tests make their own cartridge from `test/testcart.a99` with `test/asm99.py`, a small TMS9900 assembler, and a .ctg of it. `ti99-disk` makes a blank disk, saves a TI BASIC program on it, loads it back and runs it, and checks the file on the card. Without `TI99_BIOS` only `ti99-nobios` runs. Without `TI99_DISK_ROM`, `ti99-disk` only checks the message a disk gives when the ROM is missing. The simulator:

```sh
sim/run.sh src --vendor '../vendor/ds994a/*.c' --include ../vendor/ds994a \
  --src ../lib/tms9918/tms.c --src ../lib/tms9918/mirror.c --src ../lib/ay2sn/ay2sn.c \
  --src ../sdk/firmware/revc/sdk/swzip.c --usb host --card ~/my-card
```

`vendor/ds994a/VENDORED.md` lists what came from DS99/4a and what changed. `THIRD-PARTY.md` lists everything else from other projects.
