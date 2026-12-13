// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// tidisk.c -- see tidisk.h.
#include "tidisk.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "tifdc.h"
#include "strcase.h"

static fs_t *fs;
static tidisk_mem_t mem;
static void (*alive)(void);
static uint8_t sec[512];

typedef struct {
    char name[FS_NAME];
    char dir[96];
    uint32_t nsec;              // card sectors
} drive_t;
static drive_t drv[TIFDC_DRIVES];

void tidisk_init(fs_t *f, const tidisk_mem_t *m, void (*a)(void)) {
    fs = f;
    mem = *m;
    alive = a;
}

const char *tidisk_name(int d) { return drv[d].name; }
const char *tidisk_dir(int d) { return drv[d].dir; }

// ---- writing back ------------------------------------------------------------------------
// Card sector k of drive d, if either of its two TI sectors was written
static bool due(const tifdc_drive_t *t, uint32_t k) {
    const uint32_t n = 2 * k;
    return (t->dirty[n >> 3] >> (n & 7)) & 3;
}

static bool flush_one(int d) {
    tifdc_drive_t *t = &tifdc_drive[d];
    for (uint32_t k = 0; k < drv[d].nsec; k++) {
        if (!due(t, k)) continue;
        const uint32_t n = 2 * k;
        t->dirty[n >> 3] &= (uint8_t)~(3u << (n & 7));
        memcpy(sec, t->image + k * 512, 512);
        cvsd_write(mem.lbas[d * 720 + k], sec);
        return true;
    }
    t->dirty_any = false;
    return false;
}

bool tidisk_flush(void) {
    for (int d = 0; d < TIFDC_DRIVES; d++)
        if (tifdc_drive[d].dirty_any && flush_one(d)) return true;
    return false;
}

// ---- in and out ----------------------------------------------------------------------------
void tidisk_eject(int d) {
    while (tifdc_drive[d].dirty_any && flush_one(d))
        if (alive) alive();
    memset(&tifdc_drive[d], 0, sizeof tifdc_drive[d]);
    memset(&drv[d], 0, sizeof drv[d]);
    tifdc_changed();
}

bool tidisk_mount(int d, const fs_file_t *f, const char *dir, char err[40]) {
    tidisk_eject(d);
    const uint64_t size = f->size;
    if (!size || size % 256 || size > TIDISK_IMAGE || size < 2 * 256) {
        snprintf(err, 40, "NOT A SECTOR DUMP (%luK)", (unsigned long)(size >> 10));
        return false;
    }
    uint8_t *image = mem.images + (uint32_t)d * TIDISK_IMAGE;
    const uint32_t nsec = (uint32_t)((size + 511) / 512);
    if (fs_open(fs, f) != FS_OK) {
        snprintf(err, 40, "THE DISK DIDN'T OPEN");
        return false;
    }
    for (uint32_t k = 0; k < nsec; k++) {
        const uint32_t lba = fs_lba(fs, k);
        if (!lba || !cvsd_read(lba, sec)) {
            snprintf(err, 40, "THE DISK DIDN'T READ");
            return false;
        }
        mem.lbas[d * 720 + k] = lba;
        memcpy(image + k * 512, sec, 512);
        if (alive && (k & 7) == 7) alive();
    }
    tifdc_drive_t *t = &tifdc_drive[d];
    t->image = image;
    t->sectors = (uint32_t)(size / 256);
    t->protect = (f->attr & FS_A_RDONLY) != 0;
    drv[d].nsec = nsec;
    tidisk_copy(drv[d].name, sizeof drv[d].name, f->name);
    tidisk_copy(drv[d].dir, sizeof drv[d].dir, dir);
    tifdc_changed();
    return true;
}

// ---- what's on a disk ------------------------------------------------------------------------
// The directory: sector 1 lists the files' header sectors, each with the
// file's name in its first 10 bytes.
bool tidisk_file(int d, int i, char name[11]) {
    const tifdc_drive_t *t = &tifdc_drive[d];
    if (!t->image || t->sectors < 2 || i < 0 || i >= 128) return false;
    const uint8_t *dirsec = t->image + 256;
    const uint32_t s = (uint32_t)dirsec[2 * i] << 8 | dirsec[2 * i + 1];
    if (!s || s >= t->sectors) return false;
    int n = 0;
    for (; n < 10 && t->image[s * 256 + n] > ' ' && t->image[s * 256 + n] < 127; n++) name[n] = (char)t->image[s * 256 + n];
    name[n] = 0;
    return n > 0;
}

bool tidisk_has_file(int d, const char *name) {
    const tifdc_drive_t *t = &tifdc_drive[d];
    if (!t->image || t->sectors < 2) return false;
    char want[10];
    memset(want, ' ', sizeof want);
    memcpy(want, name, strlen(name) < 10 ? strlen(name) : 10);
    const uint8_t *dirsec = t->image + 256;
    for (int i = 0; i < 128; i++) {
        const uint32_t s = (uint32_t)dirsec[2 * i] << 8 | dirsec[2 * i + 1];
        if (!s) break;
        if (s < t->sectors && memcmp(t->image + s * 256, want, 10) == 0) return true;
    }
    return false;
}

// ---- the cartridge a disk needs ------------------------------------------------------------
// A name as letters and digits, lower case: "Extended Basic v110" is
// "extendedbasicv110"
static void squash(const char *s, char *out, int max) {
    int n = 0;
    for (; *s && n < max - 1; s++)
        if (isalnum((unsigned char)*s)) out[n++] = (char)tolower((unsigned char)*s);
    out[n] = 0;
}

static bool is_cart(const char *name) {
    const char *dot = strrchr(name, '.');
    return dot && (strcasecmp(dot, ".rpk") == 0 || strcasecmp(dot, ".ctg") == 0 || strcasecmp(dot, ".bin") == 0);
}

// The cartridges' usual names, other than with their PHM number: as
// their files are named by TOSEC, MAME's software list, ti99sim and others
static const struct { uint16_t phm; const char *name; bool whole; } known[] = {
    {3026, "extendedbasic", false}, {3026, "exbasic", false}, {3026, "tixb", false}, {3026, "xb", true},
    {3055, "editorassembler", false}, {3055, "editassm", false}, {3055, "editass", false}, {3055, "edasm", false},
    {3055, "ea", true}, {3041, "adventure", true}, {3042, "tunnelsofdoom", false}, {3058, "minimemory", false},
    {3058, "minimem", false}, {3035, "terminalemulator", false}, {3020, "musicmaker", false},
    {3040, "tilogo", false}, {3011, "speecheditor", false}, {3113, "multiplan", false},
};

// how well a file's name fits: 0 not at all, 3 its PHM number, 2 a usual
// name, +1 not a .bin (a .bin set's other parts follow the one found)
static int fit(const char *lname, int phm, const char *stem) {
    if (!is_cart(lname)) return 0;
    char s[80], base[80];
    tidisk_copy(base, sizeof base, lname);
    char *dot = strrchr(base, '.');
    const bool bin = strcasecmp(dot, ".bin") == 0;
    *dot = 0;
    squash(base, s, sizeof s);
    int score = 0;
    if (stem && *stem) {
        char t[80];
        squash(stem, t, sizeof t);
        const size_t n = strlen(t);
        // Name.rpk, or a .bin set's NameC.bin, NameG.bin ...
        if (strncmp(s, t, n) == 0 && (s[n] == 0 || (bin && s[n + 1] == 0))) score = 3;
    }
    if (phm) {
        char tag[12];
        snprintf(tag, sizeof tag, "phm%d", phm);
        if (strstr(s, tag)) score = 3;
        for (unsigned i = 0; !score && i < sizeof known / sizeof known[0]; i++) {
            if (known[i].phm != phm) continue;
            const size_t n = strlen(known[i].name);
            if (known[i].whole ? strcmp(s, known[i].name) == 0 || (bin && strncmp(s, known[i].name, n) == 0 && s[n + 1] == 0 && n + 1 == strlen(s))
                               : strncmp(s, known[i].name, n) == 0)
                score = 2;
        }
    }
    return score ? score + !bin : 0;
}

// the best fit in folder dir; its subfolders into subs (up to nsubs)
static int search(const char *dir, int phm, const char *stem, char path[260], fs_file_t *f, int best,
                  fs_file_t *subs, int *nsubs, int max_subs) {
    fs_dir_t *dd = &fs->dir;
    if (fs_dir_open_path(fs, dd, dir) != FS_OK) return best;
    fs_file_t e;
    int k = 0;
    while (fs_dir_next(fs, dd, &e) > 0) {
        if ((++k & 31) == 0 && alive) alive();
        if (e.attr & (FS_A_HIDDEN | FS_A_SYSTEM) || dd->lname[0] == '.') continue;
        if (e.is_dir) {
            if (subs && *nsubs < max_subs) {
                subs[*nsubs] = e;
                tidisk_copy(subs[*nsubs].name, sizeof subs[0].name, dd->lname);
                (*nsubs)++;
            }
            continue;
        }
        const int s = fit(dd->lname, phm, stem);
        if (s > best) {
            best = s;
            *f = e;
            snprintf(path, 260, "%s/%s", strcmp(dir, "/") == 0 ? "" : dir, dd->lname);
        }
    }
    return best;
}

bool tidisk_find_cart(const char *dir, int phm, const char *stem, char path[260], fs_file_t *f) {
    if (!phm && !(stem && *stem)) return false;
    int best = search(dir, phm, stem, path, f, 0, NULL, NULL, 0);
    if (best < 4 && strcasecmp(dir, "/TI99") != 0) {
        fs_file_t *subs = mem.subs;
        int n = 0;
        best = search("/TI99", phm, stem, path, f, best, subs, &n, 8);
        for (int i = 0; i < n && best < 4; i++) {
            char sub[96];
            snprintf(sub, sizeof sub, "/TI99/%s", subs[i].name);
            if (strcasecmp(sub, dir) != 0) best = search(sub, phm, stem, path, f, best, NULL, NULL, 0);
        }
    }
    return best > 0;
}
