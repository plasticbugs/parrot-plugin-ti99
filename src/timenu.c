// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// timenu.c -- see timenu.h.
#include "timenu.h"

#include <stdio.h>
#include <string.h>
#include "strcase.h"

#include "pico/stdlib.h"

#include "cvframes.h"
#include "cvinput.h"
#include "font8.h"
#include "ti99.h"
#include "tidisk.h"
#include "tifdc.h"
#include "tiload.h"

extern fs_t ti_fs;              // main.c's card

static timenu_mem_t mem;
static char start_dir[96] = "/TI99";

// ---- text on the TI's screen -------------------------------------------------------------
static void vdp_reg(int r, uint8_t v) {
    tms_write_ctrl(&ti_vdp, v);
    tms_write_ctrl(&ti_vdp, (uint8_t)(0x80 | r));
}
static void vdp_at(uint16_t a) {
    tms_write_ctrl(&ti_vdp, (uint8_t)a);
    tms_write_ctrl(&ti_vdp, (uint8_t)(0x40 | a >> 8));
}

// Graphics I: names at >0000, colours at >0380, the font's patterns at
// >0800, twice: 32-95 white on dark blue, and 128-191 the other way round,
// for the bar
#define BAR 96
static void text_mode(void) {
    static const uint8_t regs[8] = {0x00, 0xC0, 0x00, 0x0E, 0x01, 0x06, 0x01, 0xF4};
    for (int r = 0; r < 8; r++) vdp_reg(r, regs[r]);
    vdp_at(0x0300);
    tms_write_data(&ti_vdp, 0xD0);          // no sprites
    vdp_at(0x0380);
    for (int i = 0; i < 32; i++) tms_write_data(&ti_vdp, i >= 16 && i < 24 ? 0x4F : 0xF4);
    vdp_at(0x0800);
    for (int ch = 0; ch < 256; ch++) {
        const int g = ch >= 32 && ch < 96 ? ch - 32 : ch >= 32 + BAR && ch < 96 + BAR ? ch - 32 - BAR : -1;
        for (int r = 0; r < 8; r++) tms_write_data(&ti_vdp, g >= 0 ? font8[g][r] : 0);
    }    vdp_at(0x0000);
    for (int i = 0; i < 768; i++) tms_write_data(&ti_vdp, ' ');
}

// row's 32 characters: s from column col (centred with col < 0), spaces
// round it; on the bar, the whole row
static void line_bar(int row, int col, const char *s, bool bar) {
    const int len = (int)strlen(s), at = col < 0 ? (32 - len) / 2 : col;
    vdp_at((uint16_t)(row * 32));
    for (int c = 0; c < 32; c++) {
        char ch = c >= at && c - at < len ? s[c - at] : ' ';
        if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 32);
        tms_write_data(&ti_vdp, (uint8_t)((ch >= 32 && ch < 96 ? ch : '?') + (bar ? BAR : 0)));
    }
}
static void line(int row, int col, const char *s) { line_bar(row, col, s, false); }

void tiscr_message(const char *const *lines, int n) {
    text_mode();
    for (int row = 0; row < 24; row++) {
        const int k = row - 8;
        line(row, -1, k >= 0 && k < n ? lines[k] : "");
    }
}

// ---- the menu ----------------------------------------------------------------------------
#define LIST_ROW 8
#define LIST_ROWS 13
static bool open_;
static int level;               // 0: the drives; 1: the disks for one
static int drive, cur, top, nfiles;
static char dir[96], status[33];
static uint8_t last_joy = 0xFF, last_fire = 0xFF, last_key = 0x0F;
static uint32_t last_pad;
static int held, held_for;

bool timenu_is_open(void) { return open_; }

void timenu_init(const timenu_mem_t *m, const char *d) {
    mem = *m;
    if (d && *d) tidisk_copy(start_dir, sizeof start_dir, d);
}

static const char *file_name(int i) { return mem.files[mem.order[i]].name; }

static bool is_dsk(const char *n) {
    const char *dot = strrchr(n, '.');
    return n[0] != '.' && dot && strcasecmp(dot, ".dsk") == 0;
}

// the .dsk files in dir, sorted by name
static void list_files(void) {
    nfiles = 0;
    fs_dir_t *d = &ti_fs.dir;
    if (fs_dir_open_path(&ti_fs, d, dir) != FS_OK) return;
    fs_file_t e;
    while (nfiles < TIMENU_FILES && fs_dir_next(&ti_fs, d, &e) > 0) {
        if ((nfiles & 31) == 31) cvf_task(time_us_32());
        if (e.is_dir || !is_dsk(d->lname)) continue;
        mem.files[nfiles] = e;
        int k = nfiles++;
        while (k > 0 && strcasecmp(mem.files[mem.order[k - 1]].name, e.name) > 0) {
            mem.order[k] = mem.order[k - 1];
            k--;
        }
        mem.order[k] = (uint16_t)(nfiles - 1);
    }
}

// a disk's name in width characters: with TOSEC's "(Disk 2 of 3)" kept
// when the name is longer
static void short_name(const char *n, char *out, int width) {
    const int len = (int)strlen(n);
    const char *dk = strstr(n, "(Disk ");
    const char *end = dk ? strchr(dk, ')') : NULL;
    if (len <= width || !end) {
        snprintf(out, (size_t)width + 1, "%s", n);
        return;
    }
    const int tail = (int)(end + 1 - dk), head = width - tail - 1;
    snprintf(out, (size_t)width + 1, "%.*s %.*s", head > 0 ? head : 0, n, tail, dk);
}

static void draw(void) {
    char s[40], n[32];
    line(1, -1, "DISK DRIVES");
    for (int d = 0; d < 3; d++) {
        short_name(*tidisk_name(d) ? tidisk_name(d) : "-", n, 25);
        snprintf(s, sizeof s, " DSK%c %s", '1' + d, n);
        line_bar(3 + d, 0, s, level == 0 && cur == d);
    }
    if (level == 0) {
        for (int r = 6; r < 22; r++) line(r, 0, "");
        line(LIST_ROW + 1, -1, "FIRE: CHANGE THE DISK");
        line(LIST_ROW + 3, -1, "BACK: TO THE TI");
    } else {
        snprintf(s, sizeof s, "DSK%c FROM %.21s", '1' + drive, dir);
        line(6, 1, s);
        for (int r = 0; r < LIST_ROWS; r++) {
            const int i = top + r;      // 0: no disk, then the files
            if (i > nfiles) {
                line(LIST_ROW + r, 0, "");
                continue;
            }
            short_name(i ? file_name(i - 1) : "NO DISK", n, 30);
            snprintf(s, sizeof s, " %s", n);
            line_bar(LIST_ROW + r, 0, s, i == cur);
        }
    }
    line(22, -1, level ? "FIRE: PUT IT IN  BACK: DON'T" : "");
    line(23, -1, status);
}

void timenu_open(void) {
    if (open_) return;
    open_ = true;
    level = cur = top = 0;
    status[0] = 0;
    memcpy(mem.save, &ti_vdp, sizeof ti_vdp);
    ti_muted = true;
    held = held_for = 0;
    text_mode();
    if (!tifdc_present()) {
        static const char *const no[] = {"DISKS NEED TI'S DISK ROM:", "", "PUT TI-DISK.CTG IN /BIOS", "",
                                         "(OR MAME'S TI99_FDC.ZIP)", "", "", "BACK: TO THE TI"};
        tiscr_message(no, 8);
        level = -1;
        return;
    }
    draw();
}

void timenu_close(void) {
    if (!open_) return;
    open_ = false;
    memcpy(&ti_vdp, mem.save, sizeof ti_vdp);
    memset(ti_vdp.dirty, 0xFF, sizeof ti_vdp.dirty);
    ti_vdp.reg_writes++;
    ti_muted = false;
}

enum { A_UP = 1, A_DOWN, A_PGUP, A_PGDN, A_SELECT, A_BACK, A_CLOSE, A_D1, A_D2, A_D3 };

static void act(int a) {
    if (level < 0) {
        if (a == A_BACK || a == A_CLOSE || a == A_SELECT) timenu_close();
        return;
    }
    if (a == A_CLOSE || (a == A_BACK && level == 0)) {
        timenu_close();
        return;
    }
    status[0] = 0;
    const int max = level ? nfiles : 2;
    if (a == A_UP && cur > 0) cur--;
    if (a == A_DOWN && cur < max) cur++;
    if (a == A_PGUP) cur = cur > LIST_ROWS ? cur - LIST_ROWS : 0;
    if (a == A_PGDN) cur = cur + LIST_ROWS < max ? cur + LIST_ROWS : max;
    if (level == 0 && a >= A_D1) cur = a - A_D1, a = A_SELECT;
    if (a == A_BACK) {
        level = 0;
        cur = drive;
    } else if (a == A_SELECT && level == 0) {
        drive = cur;
        const char *d = tidisk_dir(drive);
        tidisk_copy(dir, sizeof dir, *d ? d : start_dir);
        list_files();
        level = 1;
        cur = 0;
        // the bar on the disk that's in the drive now
        for (int i = 0; i < nfiles; i++)
            if (strcmp(file_name(i), tidisk_name(drive)) == 0) cur = i + 1;
        top = cur > LIST_ROWS / 2 ? cur - LIST_ROWS / 2 : 0;
    } else if (a == A_SELECT) {
        if (cur == 0) {
            tidisk_eject(drive);
        } else {
            char err[40];
            line(23, -1, "READING THE DISK...");
            if (!tidisk_mount(drive, &mem.files[mem.order[cur - 1]], dir, err)) tidisk_copy(status, sizeof status, err);
            else if (tifdc_drive[drive].protect) snprintf(status, sizeof status, "READ-ONLY: WRITE-PROTECTED");
            else if (tifdc_drive[drive].sectors > TIFDC_SD_SECTORS) snprintf(status, sizeof status, "360K, DOUBLE DENSITY");
        }
        level = 0;
        cur = drive;
    }
    if (level && cur < top) top = cur;
    if (level && cur >= top + LIST_ROWS) top = cur - LIST_ROWS + 1;
    draw();
}

void timenu_key(const cvkey_t *k) {
    if (!k->down) return;
    switch (k->usage) {
    case 0x52: act(A_UP); break;
    case 0x51: act(A_DOWN); break;
    case 0x4B: case 0x50: act(A_PGUP); break;
    case 0x4E: case 0x4F: act(A_PGDN); break;
    case 0x28: case 0x58: case 0x2C: act(A_SELECT); break;
    case 0x29: case 0x2A: act(A_BACK); break;
    case 0x45: act(A_CLOSE); break;
    case 0x1E: case 0x1F: case 0x20: act(A_D1 + (k->usage - 0x1E)); break;
    default: break;
    }
}

void timenu_frame(uint8_t joy, uint8_t fire, uint8_t key, const gamepad_t *pad) {
    if (!open_) {
        last_joy = joy, last_fire = fire, last_key = key, last_pad = pad ? pad->buttons : 0;
        return;
    }
    const uint32_t b = pad ? pad->buttons : 0, dirs = pad ? cvusb_pad_dirs(pad) : 0;
    const int kd = cvin_decode_key(key & 0x0F), kl = cvin_decode_key(last_key & 0x0F);
    // pressed now and not before
    const bool l_fire = !(fire & 1) && (last_fire & 1), r_fire = !(fire & 2) && (last_fire & 2);
    const uint32_t pb = b & ~last_pad;
    if (kd >= 0 && kd != kl) {
        if (kd >= 1 && kd <= 3 && (fire & 2)) act(A_D1 + kd - 1);
        if (kd == 5 && !(fire & 2)) act(A_CLOSE);
    }
    if (l_fire || (pb & GP_SOUTH)) act(A_SELECT);
    if (r_fire || (pb & GP_EAST)) act(A_BACK);
    if (pb & (GP_HOME | GP_CAPTURE)) act(A_CLOSE);
    // the stick and the d-pad: a move, then again every 5 frames after 20
    int dir_ = 0;
    if (!(joy & 1) || (dirs & GP_UP)) dir_ = A_UP;
    else if (!(joy & 4) || (dirs & GP_DOWN)) dir_ = A_DOWN;
    else if (!(joy & 8) || (dirs & GP_LEFT)) dir_ = A_PGUP;
    else if (!(joy & 2) || (dirs & GP_RIGHT)) dir_ = A_PGDN;
    if (open_ && dir_) {
        if (dir_ != held) held = dir_, held_for = 0;
        if (held_for == 0 || (held_for >= 20 && held_for % 5 == 0)) act(dir_);
        held_for++;
    } else {
        held = 0;
    }
    last_joy = joy, last_fire = fire, last_key = key, last_pad = b;
}
