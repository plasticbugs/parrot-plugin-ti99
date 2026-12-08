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
- The disk menu: F12, Home on a pad, or 5 with the right fire button held. Pick a drive, then a disk, or NO DISK. Fire, A or Enter picks. The right fire button, B or Esc goes back

## What it needs

- The TI's ROMs as /BIOS/ti99_4a.zip (MAME's set). The menu asks for it if it's missing. If you have 994aROM.bin and 994aGROM.bin instead, keep them together and pick 994aROM.bin when it asks.
- For disks, the ROM of TI's disk controller goes next to them in /BIOS: ti-disk.ctg (ti99sim's) or ti99_fdc.zip (MAME's). Like the console's ROMs, it is TI's copyright and isn't included, so use your own copy. Without it, TI BASIC and cartridges work as before.
- Cartridges and disks go in /TI99. Press A on a .rpk or .ctg file, on any part of a .bin set (GAMEC.bin, GAMEG.bin and so on), or on a .dsk.
- Start it from the Plugins page for TI BASIC.
- Keyboards and pads need a powered USB hub between them and the cart.

There's no speech, cassette, SAMS memory or p-code card yet.

## Disks

DSK1 to DSK3 take .dsk sector dumps of 90K, 180K or 360K.

Press A on a disk and it goes in DSK1, with the rest of its set in DSK2 and DSK3 (Game_2.dsk next to Game_1.dsk, or TOSEC's "Disk 2 of 3"). The cartridge it needs goes in too: Game.rpk next to Game_1.dsk, or for TOSEC's [req. PHM 3026] a cartridge with PHM 3026 in its name (or its usual name, like Extended BASIC), from the disk's folder or /TI99. A disk with a LOAD program gets Extended BASIC.

The keys to get it going are then typed for you, each when its prompt is on the screen: the title, the cartridge, and what the disk's name asks for, like [DSK1.ADVENTURE] or [OLD DSK1.CHECKBOOK]. Press any key or button to stop it.

A cartridge opens with its own disks: Game_1.dsk to Game_3.dsk next to Game.rpk.

What the TI writes to a disk goes back into its file on the card, in place. A read-only file is a write-protected disk.

TOSEC's cartridge zips need `tools/tosec2rpk.py` (in the source) on a computer first. It makes one .rpk for each.

## Credits

- The TMS9900 and TMS9901 come from DS99/4a by Dave Bernazzani (wavemotion-dave). Thanks profusely, Dave. Free for non-commercial use: <https://github.com/wavemotion-dave/DS994a>
- Parts of its CPU core come from Classic99 by Mike Brent, used with his permission
- They came here through pico-994A, Frank Hoedemakers' port to the Raspberry Pi Pico: <https://github.com/PicoPlus-devel/pico-994A>
- The .ctg files are ti99sim's, by Marc Rousseau. The plugin reads them with its own code
- Parrot Cart SDK and libraries, by the Parrot Cart contributors, MIT: <https://github.com/plasticbugs/parrot-plugin-template>
- TinyUSB, by Ha Thach and contributors, MIT: <https://github.com/hathach/tinyusb>
- Raspberry Pi Pico SDK, BSD 3-Clause: <https://github.com/raspberrypi/pico-sdk>

TI-99/4A is a trademark of its owner. This plugin isn't made or approved by them.

## License

Free to copy and share, but not to sell, because of DS99/4a's terms. See LICENSE. Source: <https://github.com/plasticbugs/parrot-plugin-ti99>
