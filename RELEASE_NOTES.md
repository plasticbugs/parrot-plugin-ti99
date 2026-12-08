Disks, and ti99sim's cartridges.

- DSK1 to DSK3, with TI's disk controller ROM from /BIOS (ti99sim's ti-disk.ctg, or MAME's ti99_fdc.zip, which you supply). .dsk sector dumps of 90K, 180K and 360K
- What the TI writes to a disk is saved into its file on the card. A read-only file is a write-protected disk
- Press A on a disk and it starts: the rest of its set in DSK2 and DSK3, the cartridge it needs (by TOSEC's [req. PHM nnnn], or Game.rpk for Game_1.dsk), and the keys typed for you
- A cartridge opens with its own disks, Game_1.dsk to Game_3.dsk
- The disk menu changes disks while you play: F12, Home on a pad, or 5 with the right fire button
- ti99sim's .ctg cartridges open from the menu, bank-switched ones too
- tools/tosec2rpk.py makes .rpk files of TOSEC's cartridge zips, on a computer
- Without the disk ROM, everything from 0.1.0 works as before, and a disk says what's missing
- Not yet: speech, cassette, SAMS memory and the p-code card
