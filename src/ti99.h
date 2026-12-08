// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// ti99.h -- the TI-99/4A as the plugin runs it: DS994a's TMS9900 and TMS9901
// (vendor/ds994a) with 32K of memory expansion, the console's GROMs, a
// cartridge, and the TI's video and sound chips, which are the
// ColecoVision's own. Its TMS9918A is lib/tms9918's: nothing is drawn on the
// cart, its video RAM and registers are copied to the console's chip a list
// at a time (lib/tms9918/mirror.c). Its TMS9919 sound chip is register for
// register the console's SN76489 at the same clock, so its bytes go through
// lib/ay2sn as they are.
//
//   ti_power_on()               a cold start, memory cleared
//   then ti_rom(), ti_grom()... the console's ROM and GROMs (src/tiload.c)
//   ti_start()                  the CPU from the reset vector
//   ti_frame()                  one TV frame of the machine: 262 lines
//   ti_list(list)               the frame kernel's list for what it made
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "tms9918/mirror.h"
#include "tms9918/tms.h"

#define TI_LINE_CYCLES  191     // TMS9900 cycles a line at 3 MHz: 262 lines a frame at 59.94 Hz
#define TI_LINES        262
#define TI_FRAME_CYCLES (TI_LINE_CYCLES * TI_LINES)

extern uint8_t ti_cpu[0x10000];         // the CPU's 64K: the console ROM at >0000, RAM, the cart window
extern uint8_t ti_grom[0x10000];        // GROM space: the console's at >0000-5FFF, a cart's from >6000
extern tms_t ti_vdp;
extern mirror_t ti_mirror;

// The cartridge's ROM: its bytes (banks of 8K, a power of two of them) and
// how the cart switches them. Set before ti_start().
enum { TI_BANKS_PLAIN, TI_BANKS_INVERTED, TI_BANKS_CRU, TI_BANKS_MBX };
typedef struct {
    uint8_t *rom;               // NULL: no ROM (a GROM-only cart, or none)
    uint32_t size;              // bytes, a power of two of 8K banks
    int banks;                  // TI_BANKS_*
    bool minimem;               // 4K of RAM at >7000 (Mini Memory)
    bool mbx_ram;               // MBX with its 1K of RAM at >6C00
    uint8_t *super_ram;         // a Super Space cart's 32K of RAM, switched 8K at a time at >6000 (NULL: none)
} ti_cart_t;

void ti_power_on(void);
void ti_set_cart(const ti_cart_t *c);
void ti_start(void);
void ti_frame(void);
// The list for the frame just run: the sound chip, then the video RAM and
// registers that changed (mirror_frame()). Returns its length.
size_t ti_list(uint8_t *list);

// the keyboard and joysticks as the 9901 reads them (src/tikeys.c fills it)
void ti_keys_clear(void);
void ti_key(int tms_key);               // a TMS_KEY_* held this frame
void ti_alpha_lock(bool down);

uint32_t ti_cycles(void);               // the CPU's cycles so far
extern bool ti_muted;                   // the lists' sound off (the disk menu, while the TI waits)
