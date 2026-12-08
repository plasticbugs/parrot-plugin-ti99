// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// timenu.h -- the disk menu, over the TI's own screen while the TI waits,
// and the plugin's messages.
//
// The menu lists DSK1-DSK3 and what's in them. Pick a drive (up and down,
// then fire), then a disk from the folder its disk came from, or NO DISK
// to empty it. The right fire button (a pad's B, Esc) goes back a step.
// F12, a pad's Home, or the right fire button with 5 on the keypad open and
// close it. The TI's screen comes back as it was.
//
// Messages draw on the TI's screen too: the TI's video chip in Graphics I,
// with the cart menu's font, white on dark blue.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "cvsd.h"
#include "cvusb.h"

typedef struct {
    uint8_t *save;              // room for the TI's video chip (sizeof(tms_t))
    fs_file_t *files;           // room for TIMENU_FILES files
    uint16_t *order;            // and their order
} timenu_mem_t;
#define TIMENU_FILES 512

void timenu_init(const timenu_mem_t *m, const char *dir);   // dir: where disks are looked for first
bool timenu_is_open(void);
void timenu_open(void);
void timenu_close(void);
// while it's open, each key from the keyboard, and the controllers once a
// TV frame (the console's controller 1 as cvf_input() reads it; pad: NULL
// for none)
void timenu_key(const cvkey_t *k);
void timenu_frame(uint8_t joy, uint8_t fire, uint8_t key, const gamepad_t *pad);

// the TI's screen as a page of text, lines centred from row 8
void tiscr_message(const char *const *lines, int n);
