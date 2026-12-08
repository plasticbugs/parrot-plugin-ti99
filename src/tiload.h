// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// tiload.h -- the TI-99/4A's files from the card: the console's ROM and
// GROMs, and a cartridge.
//
// The console: MAME's set, ti99_4a.zip (the ROM as its high and low bytes,
// 994a_rom_hb.u610 and 994a_rom_lb.u611, and three 6K GROMs, found by their
// CRCs), or the two files other TI emulators use, 994aROM.bin (8K) and
// 994aGROM.bin (24K), in the same folder.
//
// A cartridge: a .rpk (MAME's Rom PacK: a zip with layout.xml), a .ctg
// (ti99sim's, src/tictg.c), or a .bin set named the usual way, by the
// letter before .bin:
//   C  ROM at >6000 (over 8K: banks)     D  its second 8K bank
//   G  GROM at >6000, up to 40K          8  a ROM of banks
//   9  a ROM of banks, inverted          3  the same as 9
//   0  GROMs that take the console's place
// Any part opens the set: the others are found beside it.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "cvsd.h"
#include "ti99.h"

// Where a big file and a big cartridge go. scratch: the raw file (a .rpk or
// the BIOS's zip), scratch_max bytes. big: a cartridge's ROM past what the
// plugin keeps in SRAM, big_max bytes. Both in the PSRAM on the cart.
typedef struct {
    uint8_t *scratch;
    uint32_t scratch_max;
    uint8_t *big;
    uint32_t big_max;
    uint8_t *super_ram;         // 32K for a Super Space cart's RAM
    uint8_t *work;              // 72K to unpack a .ctg in
    void (*alive)(void);        // called between sectors: the frame kernel's task
} tiload_mem_t;

// The console's ROM into ti_cpu[0..8K) and GROMs into ti_grom[0..24K), from
// the need the menu found (need_path, need: a zip, or 994aROM.bin), or else
// /BIOS/ti99_4a.zip, or 994aROM.bin and 994aGROM.bin in /BIOS (or /TI99).
// *need_bad: the need's file wasn't the TI's (cvsd_need_bad()). false with
// err (up to 32 characters, for the screen and the note) if they aren't
// there or aren't right.
bool tiload_bios(fs_t *fs, const char *need_path, const fs_file_t *need, const tiload_mem_t *m, bool *need_bad,
                 char err[40]);

// the console's ROM and GROMs from a zip already in memory (the bench's)
bool tiload_bios_zip(const uint8_t *zip, uint32_t n, const tiload_mem_t *m);

// The cartridge the menu opened (path, f: the launch block's), into the
// cartridge (c, its ROM in ti_cart_sram or m->big) and ti_grom from >6000.
// Call after tiload_bios(). false with err if it can't. name: the cart's
// name for the note (from layout.xml's listname, or the file).
bool tiload_cart(fs_t *fs, const char *path, const fs_file_t *f, const tiload_mem_t *m, ti_cart_t *c,
                 char err[40]);

// The disk controller's ROM, TI's 8K DSR, into dsr: /BIOS/ti-disk.ctg
// (ti99sim's), MAME's ti99_fdc.zip, or 994aDISK.bin or disk.bin, in /BIOS
// or /TI99, checked by its CRC. 1: there; 0: none of them on the card;
// -1: one there that isn't TI's DSR.
int tiload_disk_rom(fs_t *fs, const tiload_mem_t *m, uint8_t *dsr);

// The cartridge's ROM buffer for `bytes` (a power of two of 8K banks):
// ti_cart_sram while it fits, m->big if not, filled with 0xFF; NULL if
// it's too big. Sets c->rom and c->size.
uint8_t *tiload_cart_buffer(ti_cart_t *c, uint32_t bytes, const tiload_mem_t *m);

// A file's first max bytes into dst (the PSRAM too); false on a read error
bool tiload_read_file(fs_t *fs, const fs_file_t *f, uint8_t *dst, uint32_t max, const tiload_mem_t *m);

// an entry's name in a zip (zip[0..n), entry i, as swzip_entry() counts
// them), into name[max]: false past the last
bool tiload_zip_name(const uint8_t *zip, uint32_t n, int i, char *name, int max);

#define TI_CART_SRAM (64 * 1024)
extern uint8_t ti_cart_sram[TI_CART_SRAM];
