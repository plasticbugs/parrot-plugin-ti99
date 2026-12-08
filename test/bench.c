// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// test/bench.c -- the plugin's work for each list, for tools/armcount: the
// TI-99/4A runs a TV frame (ti_frame) and makes the list (ti_list), as in
// src/main.c's loop. The console's ROM and GROMs come from the user's
// ti99_4a.zip (--load bench_data=), a cartridge from a .bin (--load
// bench_cart=, its first 16K as two 8K banks; none: TI BASIC).
//
// BENCH_BASIC: past the title screen into TI BASIC, then a program that
// prints and scrolls without end (10 PRINT "HELLO, WORLD"; / 20 GOTO 10)
// is typed and run. Without it: the cartridge, picked from the TI's menu.
// BENCH_DISK: TI BASIC, with TI's disk DSR (8K, --load bench_dsr=) and a
// 90K disk in the PSRAM (--load 0x11700000=), and OLD DSK1.CHECKBOOK
// typed: the DSR reading the disk (Checkbook Manager's disk has it).
//
//   tools/armcount/build.sh /tmp/ti.elf test/bench.c src/tiload.c src/tictg.c src/tifdc.c src/tikeys.c \
//       sdk/firmware/revc/sdk/swzip.c --hot src/ti99.c vendor/ds994a/tms9900.c \
//       vendor/ds994a/tms9901.c lib/tms9918/tms.c lib/tms9918/mirror.c lib/ay2sn/ay2sn.c \
//       -- -Isrc -Ivendor/ds994a -DCVUSB_PADS=1 -DCVUSB_KEYBOARD=1 -DBENCH_BASIC
//   ~/armcount-venv/bin/python3 tools/armcount/armcount.py /tmp/ti.elf --from 900 --lists 1200 \
//       --load bench_data=ti99_4a.zip
// and for the disk, -DBENCH_DISK, then:
//   ... armcount.py /tmp/ti.elf --from 500 --lists 1500 --load bench_data=ti99_4a.zip \
//       --load bench_dsr=dsr.bin --load 0x11700000=checkbook.dsk
#include <stdint.h>
#include <string.h>

#include "benchclock.h"
#include "cvpsram.h"
#include "ti99.h"
#include "tifdc.h"
#include "tikeys.h"
#include "tiload.h"

uint8_t bench_data[32 * 1024];
uint8_t bench_cart[16 * 1024] = {0};
#ifdef BENCH_DISK
uint8_t bench_dsr[8 * 1024];
#endif

uint32_t cvusb_pad_dirs(const gamepad_t *p) { (void)p; return 0; }

static uint8_t list[4096];
static ti_cart_t cart;

// the keys, by frame: a press, then its release 6 frames on
typedef struct { uint16_t frame; uint8_t usage; } press_t;
static press_t script[64];
static int nscript;

static void type(uint16_t at, const char *s) {
    for (; *s; s++, at += 12) {
        uint8_t u = 0;
        if (*s >= 'A' && *s <= 'Z') u = (uint8_t)(0x04 + *s - 'A');
        else if (*s >= '1' && *s <= '9') u = (uint8_t)(0x1E + *s - '1');
        else if (*s == '0') u = 0x27;
        else if (*s == ' ') u = 0x2C;
        else if (*s == '\n') u = 0x28;
        else if (*s == ';') u = 0x33;
        else if (*s == '.') u = 0x37;
        if (u && nscript < 64) script[nscript++] = (press_t){at, u};
    }
}

static void keys(uint32_t frame) {
    for (int i = 0; i < nscript; i++) {
        if (script[i].frame == frame) tikeys_usb(&(cvkey_t){script[i].usage, 0, 0, true});
        if (script[i].frame + 6 == frame) tikeys_usb(&(cvkey_t){script[i].usage, 0, 0, false});
    }
}

#ifdef BENCH_HOST
#include <stdio.h>
#include <stdlib.h>
void bench_mark(void) {
    static uint32_t lists, limit, t0;
    if (!limit) {
        const char *n = getenv("BENCH_LISTS");
        limit = n && atoi(n) > 0 ? (uint32_t)atoi(n) : 600;
        t0 = bench_us();
    }
    if (++lists >= limit) {
        // the TI's screen as text (TI BASIC's characters are ASCII + 0x60)
        for (int r = 0; r < 24; r++) {
            char row[33];
            for (int c = 0; c < 32; c++) {
                const uint8_t v = ti_vdp.vram[(ti_vdp.reg[2] & 15) * 0x400 + r * 32 + c];
                const uint8_t a = v >= 0x80 ? (uint8_t)(v - 0x60) : v;
                row[c] = a >= 32 && a < 127 ? (char)a : '.';
            }
            row[32] = 0;
            printf("|%s|\n", row);
        }
        printf("%u lists in %u ms on this computer\n", (unsigned)lists, (unsigned)((bench_us() - t0) / 1000));
        exit(0);
    }
}
#else
void __attribute__((noinline)) bench_mark(void) { __asm volatile("" ::: "memory"); }
#endif

int main(void) {
    bench_load(bench_data, sizeof bench_data);
#ifdef BENCH_DISK
#ifdef BENCH_HOST
    // (here: BENCH_DSR=dsr.bin BENCH_DISK=checkbook.dsk)
    FILE *f = fopen(getenv("BENCH_DSR"), "rb");
    if (!f || fread(bench_dsr, 1, sizeof bench_dsr, f) != sizeof bench_dsr) return 1;
    fclose(f);
    f = fopen(getenv("BENCH_DISK"), "rb");
    if (!f || fread(CVPSRAM_CACHED + 0x700000, 1, 360 * 256, f) != 360 * 256) return 1;
    fclose(f);
#endif
    tifdc_set_rom(bench_dsr);
    tifdc_drive[0].image = CVPSRAM_CACHED + 0x700000;
    tifdc_drive[0].sectors = 360;
#endif
    ti_power_on();
    tikeys_reset();
    static const tiload_mem_t mem = {CVPSRAM_CACHED, 0x200000, CVPSRAM_CACHED + 0x200000, 0x400000,
                                     CVPSRAM_CACHED + 0x600000, NULL};
    if (!tiload_bios_zip(bench_data, sizeof bench_data, &mem)) return 1;
    type(120, " ");
#if defined(BENCH_DISK)
    type(240, "1");
    type(420, "OLD DSK1.CHECKBOOK\n");
#elif defined(BENCH_BASIC)
    type(240, "1");
    type(420, "10 PRINT HELLO;\n20 GOTO 10\nRUN\n");
#else
    cart = (ti_cart_t){bench_cart, sizeof bench_cart, TI_BANKS_PLAIN, false, false, NULL};
    type(240, "2");
#endif
    ti_set_cart(&cart);
    ti_start();
    for (uint32_t frame = 0;; frame++) {
        keys(frame);
        tikeys_frame(0xFF, 0xFF, 0x0F, 0xFF, 0xFF, 0x0F, NULL, NULL);
        ti_frame();
        ti_list(list);
        bench_mark();
    }
}

#ifndef BENCH_HOST
extern uint32_t __stack_top;
void __attribute__((naked, noreturn)) _start(void) {
    __asm volatile("ldr sp, =__stack_top\n bl main\n b .");
}
void *_sbrk(int n) { (void)n; return (void *)-1; }
#endif
