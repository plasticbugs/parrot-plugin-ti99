# TI-99/4A

A Texas Instruments TI-99/4A on the ColecoVision. It runs TI BASIC and cartridges from the card.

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

## What it needs

- The TI's ROMs as /BIOS/ti99_4a.zip (MAME's set). The menu asks for it if it's missing. If you have 994aROM.bin and 994aGROM.bin instead, keep them together and pick 994aROM.bin when it asks.
- Cartridges go in /TI99. Press A on a .rpk file, or on any part of a .bin set (GAMEC.bin, GAMEG.bin and so on).
- Start it from the Plugins page for TI BASIC.
- Keyboards and pads need a powered USB hub between them and the cart.

There's no speech, disk drive, cassette, SAMS memory or p-code card yet.

## Credits

- The TMS9900 and TMS9901 come from DS99/4a by Dave Bernazzani (wavemotion-dave). Thanks profusely, Dave. Free for non-commercial use: <https://github.com/wavemotion-dave/DS994a>
- Parts of its CPU core come from Classic99 by Mike Brent, used with his permission
- They came here through pico-994A, Frank Hoedemakers' port to the Raspberry Pi Pico: <https://github.com/PicoPlus-devel/pico-994A>
- Parrot Cart SDK and libraries, by the Parrot Cart contributors, MIT: <https://github.com/plasticbugs/parrot-plugin-template>
- TinyUSB, by Ha Thach and contributors, MIT: <https://github.com/hathach/tinyusb>
- Raspberry Pi Pico SDK, BSD 3-Clause: <https://github.com/raspberrypi/pico-sdk>

TI-99/4A is a trademark of its owner. This plugin isn't made or approved by them.

## License

Free to copy and share, but not to sell, because of DS99/4a's terms. See LICENSE. Source: <https://github.com/plasticbugs/parrot-plugin-ti99>

## How it works

The TI's CPU runs on the cart. Its video chip, the TMS9918A, is the same chip the ColecoVision has, so nothing is drawn on the cart: the TI's video memory and registers are copied to the console's chip every frame (the kit's `lib/tms9918`). Its sound chip works like the console's SN76489 at the same pitches, so its writes go to the console's chip (`lib/ay2sn`).

A TI frame takes about 3 ms of the cart's 16.7 at 150 MHz, in TI BASIC and in a cartridge (`test/bench.c` with the kit's `tools/armcount`), so it runs at the TI's full 60 frames a second.

Typed keys wait in a short queue, and each one stays down until the TI has scanned the keyboard. The TI has no keyboard buffer, so without this, keys typed while TI BASIC is busy would be lost.

The .rpk boards are set up the way DS99/4a sets them up. `standard`, `paged` and `paged378` are tested, and so are .bin sets with C, D, 8 and 9 files (9 is inverted). `paged12k`, `paged16k`, `paged377`, `paged379i`, `pagedcru`, `minimem`, `mbx`, `super` and `gromemu` aren't tested yet, and `paged7` (TI-Calc) doesn't work. Up to 64K of ROM stays in the RP2350's RAM. Bigger ones, up to 4 MB, go in the PSRAM.

## Building

```sh
cmake -B build -G Ninja -DPICO_SDK_PATH=$HOME/pico-sdk
ninja -C build                      # build/TI99.CVP
```

## Testing

```sh
TI99_BIOS=/path/to/ti99_4a.zip test/run.sh ti99 ti99-cart ti99-usb ti99-nobios
```

The tests make their own cartridge from `test/testcart.a99` with `test/asm99.py`, a small TMS9900 assembler. Without `TI99_BIOS` only `ti99-nobios` runs. The simulator:

```sh
sim/run.sh src --vendor '../vendor/ds994a/*.c' --include ../vendor/ds994a \
  --src ../lib/tms9918/tms.c --src ../lib/tms9918/mirror.c --src ../lib/ay2sn/ay2sn.c \
  --src ../sdk/firmware/revc/sdk/swzip.c --usb host --card ~/my-card
```

`vendor/ds994a/VENDORED.md` lists what came from DS99/4a and what changed. `THIRD-PARTY.md` lists everything else from other projects.
