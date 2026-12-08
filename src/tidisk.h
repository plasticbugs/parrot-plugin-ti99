// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// tidisk.h -- the disks on the card: .dsk images put in DSK1-DSK3
// (tifdc.h's drives), what the TI writes put back, and the cartridge a
// disk needs.
//
// An image is read whole into the PSRAM when it goes in a drive, and the
// card sectors it lies in are noted. A sector the TI writes is marked, and
// written back in place: a card sector a frame as the TI goes on, the rest
// before a disk comes out and on the way back to the menu. Nothing else on the card changes: no file is made,
// grown or renamed. A file marked read-only on the card is a
// write-protected disk.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "cvsd.h"
#include "tiload.h"

typedef struct {
    uint8_t *images;            // 3 x TIDISK_IMAGE bytes for the drives' images
    uint32_t *lbas;             // 3 x 720 card sectors
    fs_file_t *subs;            // 8 folders, while a cartridge is looked for
} tidisk_mem_t;
#define TIDISK_IMAGE 0x5A000    // 360K

// s into d (n bytes), cut short if it must be
static inline void tidisk_copy(char *d, size_t n, const char *s) {
    size_t i = 0;
    for (; s[i] && i + 1 < n; i++) d[i] = s[i];
    d[i] = 0;
}

void tidisk_init(fs_t *fs, const tidisk_mem_t *m, void (*alive)(void));
// Put the file f (in folder dir, "/TI99") in drive d (0-2). false with
// err (up to 32 characters) if it isn't a disk image this reads.
bool tidisk_mount(int d, const fs_file_t *f, const char *dir, char err[40]);
void tidisk_eject(int d);
const char *tidisk_name(int d);         // the file's name ("" for none)
const char *tidisk_dir(int d);          // its folder ("" for none)
// Write back one card sector the TI changed; true if there's more to write
bool tidisk_flush(void);

// The disk image has a file of this name (10 characters at most)
bool tidisk_has_file(int d, const char *name);
// The name of the disk's file i (0 on, in the disk's order), without its
// spaces; false if there's no such file
bool tidisk_file(int d, int i, char name[11]);

// The cartridge for a disk: the file in dir or in /TI99 (and the folders
// in /TI99) whose name has "PHM nnnn" (phm), or one of that cartridge's
// usual names; or for a disk "Name_1.dsk", the cartridge "Name" beside it
// (stem). path gets its path, f the file. false if there's none.
bool tidisk_find_cart(const char *dir, int phm, const char *stem, char path[260], fs_file_t *f);
