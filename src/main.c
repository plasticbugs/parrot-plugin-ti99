// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// TI-99/4A: a Texas Instruments TI-99/4A on the ColecoVision. The TI's
// TMS9900 runs on the cart (DS994a's core, vendor/ds994a); its video and
// sound chips are the ColecoVision's own, so its picture and sound are
// copied to the console's chips a frame at a time (src/ti99.c).
//
// It starts with the console's ROM and GROMs from /BIOS/ti99_4a.zip (the
// menu asks for it if it isn't there), and a cartridge if the menu opened
// one (.rpk, or a .bin set). With none it is the TI's title screen, and
// TI BASIC.
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "pico/stdlib.h"

#include "cvdiag.h"
#include "cvframes.h"
#include "cvpsram.h"
#include "cvsd.h"
#include "cvusb.h"
#include "font8.h"
#include "gbkernel.h"
#include "handoff.h"
#include "ti99.h"
#include "tikeys.h"
#include "tiload.h"

static fs_t fs;
static ti_cart_t cart;
static char name[16] = "BASIC";        // the cartridge's, for the note
static uint8_t list[CVF_LIST_MAX];

static void alive(void) { cvf_task(time_us_32()); }

// ---- a message, on the TI's own screen ---------------------------------------------------
// Graphics I on the emulated chip, which the lists copy to the console as
// they copy the TI's: names at >0000, colours at >0380, the font's
// patterns at >0800.
static void vdp_reg(int r, uint8_t v) {
    tms_write_ctrl(&ti_vdp, v);
    tms_write_ctrl(&ti_vdp, (uint8_t)(0x80 | r));
}
static void vdp_at(uint16_t a) {
    tms_write_ctrl(&ti_vdp, (uint8_t)a);
    tms_write_ctrl(&ti_vdp, (uint8_t)(0x40 | a >> 8));
}

static void message(const char *const *lines, int n) {
    static const uint8_t regs[8] = {0x00, 0xC0, 0x00, 0x0E, 0x01, 0x06, 0x01, 0xF4};
    for (int r = 0; r < 8; r++) vdp_reg(r, regs[r]);
    vdp_at(0x0300);
    tms_write_data(&ti_vdp, 0xD0);          // no sprites
    vdp_at(0x0380);
    for (int i = 0; i < 32; i++) tms_write_data(&ti_vdp, 0xF4);     // white on dark blue
    vdp_at(0x0800);
    for (int ch = 0; ch < 128; ch++)
        for (int r = 0; r < 8; r++) tms_write_data(&ti_vdp, ch >= 32 && ch < 96 ? font8[ch - 32][r] : 0);
    vdp_at(0x0000);
    for (int row = 0; row < 24; row++) {
        const int k = row - 8;
        const char *s = k >= 0 && k < n ? lines[k] : "";
        const int len = (int)strlen(s), at = (32 - len) / 2;
        for (int col = 0; col < 32; col++) {
            char c = col >= at && col - at < len ? s[col - at] : ' ';
            if (c >= 'a' && c <= 'z') c = (char)(c - 32);
            tms_write_data(&ti_vdp, (uint8_t)(c >= 32 && c < 96 ? c : '?'));
        }
    }
}

// ---- the start -------------------------------------------------------------------------
// The cart's name from its file: the last part, without the extension and,
// for a .bin set, the part's letter.
static void name_from(const char *path) {
    const char *s = strrchr(path, '/');
    s = s ? s + 1 : path;
    size_t n = strlen(s);
    const char *dot = strrchr(s, '.');
    if (dot) {
        const bool bin = strcasecmp(dot, ".bin") == 0;
        n = (size_t)(dot - s);
        if (bin && n > 1) n--;
    }
    if (n > sizeof name - 1) n = sizeof name - 1;
    for (size_t i = 0; i < n; i++) name[i] = s[i] >= 'a' && s[i] <= 'z' ? (char)(s[i] - 32) : s[i];
    name[n] = 0;
}

static bool start(char err[40]) {
    if (!cvpsram_init()) {
        snprintf(err, 40, "NO PSRAM");
        return false;
    }
    // the PSRAM: 2 MB for a file as it is on the card, 4 MB for a big
    // cartridge's ROM, 32K for a Super Space cart's RAM
    const tiload_mem_t mem = {CVPSRAM_CACHED, 0x200000, CVPSRAM_CACHED + 0x200000, 0x400000,
                              CVPSRAM_CACHED + 0x600000, alive};
    if (!cvsd_card_in() || (!cvsd_resume() && !cvsd_init()) || fs_mount(&fs, cvsd_read) != FS_OK) {
        snprintf(err, 40, "THE CARD DIDN'T START");
        return false;
    }
    alive();
    fs_file_t need;
    const char *need_path = cvsd_need(0, &need);
    bool need_bad = false;
    if (!tiload_bios(&fs, need_path, need_path ? &need : NULL, &mem, &need_bad, err)) {
        if (need_bad) cvsd_need_bad(0);
        return false;
    }
    const cvl_t *b = cvf_launch();
    if (b && b->path[0]) {
        fs_file_t f;
        cvsd_launched_file(b, &f);
        name_from(b->path);
        if (!tiload_cart(&fs, b->path, &f, &mem, &cart, err)) return false;
    }
    return true;
}

// ---- the note: the menu's bottom line after RESET ----------------------------------------
static uint32_t ti_frames, busy_us, note_at, note_frames, note_tv;

static void note(void) {
    const uint32_t now = time_us_32();
    if (now - note_at < 1000000) return;
    const uint32_t tv = cvf_frames() - note_tv, frames = ti_frames - note_frames;
    static char s[80];
    // TI frames against the TV's in the last second, and the CPU's time for one
    const uint32_t per = frames ? busy_us / frames : 0;
    snprintf(s, sizeof s, "TI99 %.10s %lu/%lu %lu.%lums", name, (unsigned long)frames, (unsigned long)tv,
             (unsigned long)(per / 1000), (unsigned long)(per % 1000 / 100));
    s[32] = 0;                  // the note's most
    cvf_note(s);
    note_at = now;
    note_frames = ti_frames;
    note_tv = cvf_frames();
    busy_us = 0;
}

int main(void) {
    static const cvf_config_t cfg = {gbkernel_bin, GBKERNEL_BIN_LEN, handoff_bin, HANDOFF_BIN_LEN};
    cvf_start(&cfg);
    cvd_start();
    cvf_note("TI99 starting");
    ti_power_on();
    tikeys_reset();

    char err[40] = "";
    const bool ok = start(err);
    if (ok) {
        ti_set_cart(&cart);
        ti_start();
        cvf_note("TI99 running");
    } else {
        const char *lines[] = {"TI-99/4A", "", err, "", "RESET: BACK TO THE MENU"};
        message(lines, 5);
        static char s[33];
        snprintf(s, sizeof s, "TI99: %.26s", err);
        cvf_note(s);
    }
    cvusb_start();              // after the kernel's start: a host, for the hub's keyboard and pads

    bool pending = false;       // a list made and not taken yet
    uint32_t seen = cvf_frames();
    size_t len = 0;
    note_at = time_us_32();
    note_tv = seen;
    for (;;) {
        const uint32_t t = time_us_32();
        cvf_task(t);            // RESET, the console off, the menu combination: back to the menu
        cvusb_task();
        cvkey_t k;
        while (cvusb_key(&k)) tikeys_usb(&k);
        // never drop a list: the mirror already counts on it
        if (pending && cvf_publish(list, len)) pending = false;
        if (pending || cvf_frames() == seen) continue;
        seen = cvf_frames();
        if (ok) {
            uint8_t j1, f1, k1, j2, f2, k2;
            cvf_input(&j1, &f1, &k1);
            cvf_input2(&j2, &f2, &k2);
            gamepad_t p1, p2;
            const bool has1 = cvusb_pad(0, &p1), has2 = cvusb_pad(1, &p2);
            tikeys_frame(j1, f1, k1, j2, f2, k2, has1 ? &p1 : NULL, has2 ? &p2 : NULL);
            const uint32_t t0 = time_us_32();
            ti_frame();
            busy_us += time_us_32() - t0;
            ti_frames++;
            note();
        }
        len = ti_list(list);
        pending = true;
    }
}
