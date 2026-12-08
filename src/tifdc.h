// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// tifdc.h -- the TI-99/4A's disk controller (PHP1240): TI's DSR ROM (the
// user's, from the card) at >4000 when CRU bit >1100 is on, and the
// FD1771 chip under it, written here from the chip's data sheet. Its
// registers are at >5FF0->5FFE, with the data bus inverted as on the
// card. Commands finish at once: a sector is in the image when the DSR
// asks for its first byte.
//
// Three drives, DSK1-DSK3, each a sector dump (.dsk, "V9T9": the logical
// sectors in order, 256 bytes each) in the PSRAM. The DSR turns a logical
// sector into a track, side and sector for its 40-track, 9-sector,
// single-density drives; this turns them back the same way, so any image
// of up to 720 sectors (180K) reads as the DSR meant. Up to 1440 sectors
// (360K, double density, which TI's controller never read) work too: while
// one is in a drive, the DSR's copy in the TI's memory gets 6 words
// changed so it counts 18 sectors a track and 1440 a disk (tifdc_dd).
//
// Sectors the TI writes go into the image and are marked; tidisk.c puts
// them back on the card.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define TIFDC_DRIVES 3
#define TIFDC_SD_SECTORS 720            // 40 tracks, 9 sectors, 2 sides
#define TIFDC_MAX_SECTORS 1440          // 360K

typedef struct {
    uint8_t *image;                     // the sectors, 256 bytes each (NULL: no disk)
    uint32_t sectors;
    bool protect;                       // write-protected (a read-only file)
    bool dirty_any;
    uint8_t dirty[TIFDC_MAX_SECTORS / 8];   // sectors written since tidisk_flush()
} tifdc_drive_t;

extern tifdc_drive_t tifdc_drive[TIFDC_DRIVES];

// The DSR: TI's 8K (rom, kept by the caller, in the PSRAM), or NULL for no
// controller at all (as 0.1.0: nothing at CRU >1100).
void tifdc_set_rom(const uint8_t *rom);
bool tifdc_present(void);
// The TI's power on: the DSR off, the chip's registers cleared, the heads
// on track 0. Call after TMS9900_Reset() (which sets the memory map).
void tifdc_reset(void);
// A drive's image changed (put in, taken out): the double-density patch
// follows what is in the drives.
void tifdc_changed(void);
void tifdc_frame(void);                 // once a TI frame

// the core's calls (ti99_port.h)
uint8_t ReadTICCRegister(uint16_t a);
void WriteTICCRegister(uint16_t a, uint8_t v);
void disk_cru_write(uint16_t a, uint8_t v);
uint8_t disk_cru_read(uint16_t a);
