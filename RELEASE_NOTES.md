The first release. TI-99/4A runs TI BASIC, cartridges and disks from the SD card.

- It needs the TI's ROMs as `/BIOS/ti99_4a.zip` (MAME's set). The menu asks for it if it's missing. No ROMs, cartridges or disks come with it.
- Cartridges open as .rpk, .ctg (ti99sim's) and .bin sets. Put them in `/TI99`.
- Disks: DSK1 to DSK3 with .dsk files, and TI's disk controller ROM from `/BIOS` (ti99sim's `ti-disk.ctg` or MAME's `ti99_fdc.zip`). What the TI writes to a disk is saved in its file on the card.
- Press A on a disk and it starts, with the cartridge it needs and the keys typed for you.
- A USB keyboard is the TI's keyboard. The controllers and USB pads are the joysticks.
- There's no speech, cassette, SAMS memory or p-code card yet.

Source: https://github.com/plasticbugs/parrot-plugin-ti99/tree/v0.2.0
