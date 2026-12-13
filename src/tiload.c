// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// tiload.c -- see tiload.h. The .rpk layouts follow MAME's ti99 cartridge
// boards (src/devices/bus/ti99/gromport/cartridges.cpp): which socket a file
// goes in, and how each board switches its banks.
#include "tiload.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "swzip.h"
#include "tictg.h"
#include "strcase.h"

uint8_t ti_cart_sram[TI_CART_SRAM] __attribute__((aligned(4)));

static uint8_t sec[512];

// ---- files -----------------------------------------------------------------------------
// A file's first max bytes into dst, through a sector buffer (dst may be the
// PSRAM). false on a read error.
bool tiload_read_file(fs_t *fs, const fs_file_t *f, uint8_t *dst, uint32_t max, const tiload_mem_t *m) {
    if (fs_open(fs, f) != FS_OK) return false;
    const uint32_t n = f->size < max ? (uint32_t)f->size : max;
    for (uint32_t k = 0; k * 512 < n; k++) {
        const uint32_t lba = fs_lba(fs, k);
        if (!lba || !cvsd_read(lba, sec)) return false;
        const uint32_t left = n - k * 512;
        memcpy(dst + k * 512, sec, left < 512 ? left : 512);
        if (m->alive && (k & 7) == 7) m->alive();
    }
    if (m->alive) m->alive();
    return true;
}

static bool find(fs_t *fs, const char *path, fs_file_t *f) {
    return fs_find(fs, path, f) == FS_OK && !f->is_dir;
}

static bool ends_with(const char *s, const char *end) {
    const size_t n = strlen(s), e = strlen(end);
    if (n < e) return false;
    for (size_t i = 0; i < e; i++)
        if (tolower((unsigned char)s[n - e + i]) != tolower((unsigned char)end[i])) return false;
    return true;
}

// ---- zips ------------------------------------------------------------------------------
static uint32_t le16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }
static uint32_t le32(const uint8_t *p) { return le16(p) | le16(p + 2) << 16; }

// The central directory's entry i, walked as swzip_entry() walks it
bool tiload_zip_name(const uint8_t *zip, uint32_t n, int i, char *name, int max) {
    if (n < 22 || max < 1) return false;
    uint32_t end = n - 22;
    for (;; end--) {
        if (le32(zip + end) == 0x06054B50) break;
        if (!end || n - end > 0x10000 + 22) return false;
    }
    const uint32_t count = le16(zip + end + 10);
    uint32_t at = le32(zip + end + 16);
    if (i < 0 || (uint32_t)i >= count) return false;
    for (int k = 0;; k++) {
        if (at + 46 > n || le32(zip + at) != 0x02014B50) return false;
        if (k == i) break;
        at += 46 + le16(zip + at + 28) + le16(zip + at + 30) + le16(zip + at + 32);
    }
    uint32_t len = le16(zip + at + 28);
    if (at + 46 + len > n) return false;
    if (len > (uint32_t)max - 1) len = (uint32_t)max - 1;
    memcpy(name, zip + at + 46, len);
    name[len] = 0;
    return true;
}

// the entry whose name (its last part) is `want`, any case: its index, or -1
static int zip_find(const uint8_t *zip, uint32_t n, const char *want, swzip_entry_t *e) {
    char name[128];
    for (int i = 0; tiload_zip_name(zip, n, i, name, sizeof name); i++) {
        const char *base = strrchr(name, '/');
        base = base ? base + 1 : name;
        if (strcasecmp(base, want) == 0 && swzip_entry(zip, n, i, e)) return i;
    }
    return -1;
}

// ---- the console -----------------------------------------------------------------------
// MAME 0.288's ti99_4a: ROM_LOAD16_BYTE of the ROM's high bytes (even
// addresses) and low bytes (odd), and the three GROMs at >0000, >2000, >4000.
enum { P_HB, P_LB, P_G0, P_G1, P_G2, P_ROM8K, P_GROM24K, P_PARTS };
static const struct { uint32_t crc, size; } bios_part[] = {
    {0xee859c5f, 0x1000}, {0x37859301, 0x1000}, {0x2445a5e8, 0x1800}, {0xb8f367ab, 0x1800}, {0xe0bb5341, 0x1800},
};

static void place_rom8k(const uint8_t *rom) { memcpy(ti_cpu, rom, 0x2000); }
static void place_grom(const uint8_t *g, uint32_t size) {
    if (size >= 0x6000) memcpy(ti_grom, g, 0x6000);             // three GROMs at their 8K places
    else
        for (int k = 0; k < 3; k++) memcpy(ti_grom + 0x2000 * k, g + 0x1800 * k, 0x1800);   // three 6K, one after another
}

// the console's ROM starts with its reset vector: workspace >83E0, PC >0024
static bool bios_ok(void) {
    return ti_cpu[0] == 0x83 && ti_cpu[1] == 0xE0 && ti_cpu[2] == 0x00 && ti_cpu[3] == 0x24;
}

static bool bios_from_zip(const uint8_t *zip, uint32_t n, const tiload_mem_t *m) {
    bool have[P_PARTS] = {false};
    uint8_t *part = m->big;     // (the PSRAM: nothing is in it yet)
    swzip_entry_t e;
    for (int i = 0; swzip_entry(zip, n, i, &e); i++) {
        int p = -1;
        for (int k = 0; k < 5; k++)
            if (e.crc == bios_part[k].crc && e.usize == bios_part[k].size) p = k;
        if (p < 0) {
            // not MAME's: the other emulators' two files, by size
            if (e.usize == 0x2000 && !have[P_ROM8K]) {
                if (!swzip_read(&e, ti_cpu)) return false;
                have[P_ROM8K] = bios_ok();
            } else if ((e.usize == 0x6000 || e.usize == 0x4800) && !have[P_GROM24K] && e.usize <= 0x6000) {
                // read into the GROM space's top, which the cart's GROMs fill later
                if (!swzip_read(&e, ti_grom + 0xA000)) return false;
                place_grom(ti_grom + 0xA000, e.usize);
                have[P_GROM24K] = true;
            }
            continue;
        }
        if (!swzip_read(&e, part)) return false;
        if (p == P_HB || p == P_LB)
            for (int k = 0; k < 0x1000; k++) ti_cpu[2 * k + (p == P_LB)] = part[k];
        else
            memcpy(ti_grom + 0x2000 * (p - P_G0), part, 0x1800);
        have[p] = true;
    }
    memset(ti_grom + 0xA000, 0xFF, 0x6000);
    const bool rom = (have[P_HB] && have[P_LB]) || have[P_ROM8K];
    const bool grom = (have[P_G0] && have[P_G1] && have[P_G2]) || have[P_GROM24K];
    return rom && grom && bios_ok();
}

// 994aROM.bin at rom; 994aGROM.bin beside it
static bool bios_from_bins(fs_t *fs, const char *rom_path, const tiload_mem_t *m) {
    fs_file_t f;
    if (!find(fs, rom_path, &f) || f.size != 0x2000 || !tiload_read_file(fs, &f, m->scratch, 0x2000, m)) return false;
    place_rom8k(m->scratch);
    char path[260];
    snprintf(path, sizeof path, "%s", rom_path);
    char *slash = strrchr(path, '/');
    snprintf(slash ? slash + 1 : path, sizeof path - (size_t)(slash ? slash + 1 - path : 0), "994aGROM.bin");
    if (!find(fs, path, &f) || (f.size != 0x6000 && f.size != 0x4800)) return false;
    if (!tiload_read_file(fs, &f, m->scratch, 0x6000, m)) return false;
    place_grom(m->scratch, (uint32_t)f.size);
    return bios_ok();
}

bool tiload_bios_zip(const uint8_t *zip, uint32_t n, const tiload_mem_t *m) { return bios_from_zip(zip, n, m); }

static bool bios_from_zip_file(fs_t *fs, const fs_file_t *f, const tiload_mem_t *m) {
    if (f->size > m->scratch_max || !tiload_read_file(fs, f, m->scratch, m->scratch_max, m)) return false;
    return bios_from_zip(m->scratch, (uint32_t)f->size, m);
}

bool tiload_bios(fs_t *fs, const char *need_path, const fs_file_t *need, const tiload_mem_t *m, bool *need_bad,
                 char err[40]) {
    fs_file_t f;
    *need_bad = false;
    if (need_path && need && need->size) {
        if (ends_with(need_path, ".zip") ? bios_from_zip_file(fs, need, m) : bios_from_bins(fs, need_path, m))
            return true;
        *need_bad = true;       // the file the menu found isn't the TI's: then where it usually is
    }
    static const char *const zips[] = {"/BIOS/ti99_4a.zip", "/TI99/ti99_4a.zip"};
    for (unsigned i = 0; i < sizeof zips / sizeof zips[0]; i++)
        if (find(fs, zips[i], &f) && bios_from_zip_file(fs, &f, m)) return true;
    if (bios_from_bins(fs, "/BIOS/994aROM.bin", m) || bios_from_bins(fs, "/TI99/994aROM.bin", m)) return true;
    snprintf(err, 40, *need_bad ? "TI ROMS NOT IN THE BIOS ZIP" : "NEED /BIOS/TI99_4A.ZIP");
    return false;
}

// ---- cartridges ------------------------------------------------------------------------
static uint32_t pow2_banks(uint32_t bytes) {
    uint32_t size = 0x2000;
    while (size < bytes) size <<= 1;
    return size;
}

uint8_t *tiload_cart_buffer(ti_cart_t *c, uint32_t bytes, const tiload_mem_t *m) {
    const uint32_t size = pow2_banks(bytes);
    uint8_t *p = size <= TI_CART_SRAM ? ti_cart_sram : size <= m->big_max ? m->big : NULL;
    if (!p) return NULL;
    memset(p, 0xFF, size);
    c->rom = p;
    c->size = size;
    return p;
}

static void invert_banks(ti_cart_t *c) {
    const uint32_t n = c->size / 0x2000;
    for (uint32_t i = 0; i < n / 2; i++) {
        uint8_t *a = c->rom + i * 0x2000, *b = c->rom + (n - 1 - i) * 0x2000;
        for (uint32_t k = 0; k < 0x2000; k++) {
            const uint8_t t = a[k];
            a[k] = b[k];
            b[k] = t;
        }
    }
}

// ---- .rpk: layout.xml ------------------------------------------------------------------
#define RPK_MAX 8
typedef struct {
    char pcb[16];
    char listname[24];
    int nrom, nsock;
    struct { char id[24], file[64]; } rom[RPK_MAX];
    struct { char id[24], uses[24]; } sock[RPK_MAX];
} layout_t;

static void copy_val(char *dst, size_t max, const char *v, size_t n) {
    if (n > max - 1) n = max - 1;
    memcpy(dst, v, n);
    dst[n] = 0;
}

// A few lines of XML: each element's name and its attributes, all we need
static void parse_layout(const char *x, size_t n, layout_t *l) {
    memset(l, 0, sizeof *l);
    size_t i = 0;
    while (i < n) {
        if (x[i++] != '<') continue;
        if (i < n && (x[i] == '?' || x[i] == '!' || x[i] == '/')) continue;
        char el[16];
        size_t k = 0;
        while (i < n && (isalnum((unsigned char)x[i]) || x[i] == '_') && k < sizeof el - 1) el[k++] = x[i++];
        el[k] = 0;
        const bool is_rom = strcmp(el, "rom") == 0, is_sock = strcmp(el, "socket") == 0;
        if (is_rom && l->nrom < RPK_MAX) l->nrom++;
        if (is_sock && l->nsock < RPK_MAX) l->nsock++;
        while (i < n && x[i] != '>') {
            while (i < n && isspace((unsigned char)x[i])) i++;
            char at[16];
            k = 0;
            while (i < n && (isalnum((unsigned char)x[i]) || x[i] == '_') && k < sizeof at - 1) at[k++] = x[i++];
            at[k] = 0;
            if (!k) {
                if (i < n && x[i] != '>') i++;
                continue;
            }
            while (i < n && isspace((unsigned char)x[i])) i++;
            if (i >= n || x[i] != '=') continue;
            i++;
            while (i < n && isspace((unsigned char)x[i])) i++;
            if (i >= n || (x[i] != '"' && x[i] != '\'')) continue;
            const char q = x[i++];
            const size_t v0 = i;
            while (i < n && x[i] != q) i++;
            const char *v = x + v0;
            const size_t vn = i - v0;
            if (i < n) i++;
            if (strcmp(el, "pcb") == 0 && strcmp(at, "type") == 0) copy_val(l->pcb, sizeof l->pcb, v, vn);
            if (strcmp(el, "romset") == 0 && strcmp(at, "listname") == 0) copy_val(l->listname, sizeof l->listname, v, vn);
            if (is_rom && l->nrom) {
                if (strcmp(at, "id") == 0) copy_val(l->rom[l->nrom - 1].id, sizeof l->rom[0].id, v, vn);
                if (strcmp(at, "file") == 0) copy_val(l->rom[l->nrom - 1].file, sizeof l->rom[0].file, v, vn);
            }
            if (is_sock && l->nsock) {
                if (strcmp(at, "id") == 0) copy_val(l->sock[l->nsock - 1].id, sizeof l->sock[0].id, v, vn);
                if (strcmp(at, "uses") == 0) copy_val(l->sock[l->nsock - 1].uses, sizeof l->sock[0].uses, v, vn);
            }
        }
    }
}

// the zip entry in the socket `sock`, or -1 (no such socket, or its file missing)
static int socket_entry(const uint8_t *zip, uint32_t n, const layout_t *l, const char *sock, swzip_entry_t *e) {
    for (int s = 0; s < l->nsock; s++) {
        if (strcasecmp(l->sock[s].id, sock) != 0) continue;
        for (int r = 0; r < l->nrom; r++)
            if (strcasecmp(l->rom[r].id, l->sock[s].uses) == 0) return zip_find(zip, n, l->rom[r].file, e);
    }
    return -1;
}

static bool load_rpk(const uint8_t *zip, uint32_t n, const tiload_mem_t *m, ti_cart_t *c, char err[40]) {
    swzip_entry_t e;
    if (zip_find(zip, n, "layout.xml", &e) < 0 || e.usize > 4096) {
        snprintf(err, 40, "NOT A CARTRIDGE (NO LAYOUT.XML)");
        return false;
    }
    char *xml = (char *)m->big;     // (the PSRAM, until the cart's ROM goes there)
    static layout_t l;
    if (!swzip_read(&e, (uint8_t *)xml)) goto bad;
    parse_layout(xml, e.usize, &l);
    const char *pcb = l.pcb;
    if (strcmp(pcb, "super") == 0) c->super_ram = m->super_ram;

    // the GROMs, at >6000
    if (socket_entry(zip, n, &l, "grom_socket", &e) >= 0) {
        if (e.usize > 0xA000 || !swzip_read(&e, ti_grom + 0x6000)) goto bad;
    }

    swzip_entry_t r1, r2;
    const bool has1 = socket_entry(zip, n, &l, "rom_socket", &r1) >= 0;
    const bool has2 = socket_entry(zip, n, &l, "rom2_socket", &r2) >= 0;
    if (!has1) return true;                         // a GROM-only cart
    if (has2 && r1.usize <= 0x1000) {
        // paged12k (Extended BASIC's real ROMs): 4K fixed at >6000 and two
        // 4K banks at >7000, as two 8K banks with the fixed 4K in each
        uint8_t *rom2 = m->big;     // (the PSRAM: the cart is in SRAM)
        uint8_t *p = tiload_cart_buffer(c, 0x4000, m);
        if (!p || r1.usize > 0x1000 || r2.usize > 0x2000) goto bad;
        if (!swzip_read(&r1, p) || !swzip_read(&r2, rom2)) goto bad;
        memcpy(p + 0x2000, p, 0x1000);
        memcpy(p + 0x1000, rom2, 0x1000);
        memcpy(p + 0x3000, rom2 + 0x1000, 0x1000);
        c->banks = TI_BANKS_PLAIN;
        return true;
    }
    if (has2) {
        // paged, paged16k: 8K at >6000 and a second 8K bank, by writes to >6000 and >6002
        uint8_t *p = tiload_cart_buffer(c, 0x4000, m);
        if (!p || r1.usize > 0x2000 || r2.usize > 0x2000) goto bad;
        if (!swzip_read(&r1, p) || !swzip_read(&r2, p + 0x2000)) goto bad;
        c->banks = TI_BANKS_PLAIN;
        return true;
    }
    uint8_t *p = tiload_cart_buffer(c, r1.usize, m);
    if (!p) {
        snprintf(err, 40, "CART TOO BIG (%luK)", (unsigned long)(r1.usize >> 10));
        return false;
    }
    if (!swzip_read(&r1, p)) goto bad;
    c->banks = TI_BANKS_PLAIN;
    if (strcmp(pcb, "paged379i") == 0) {
        c->banks = TI_BANKS_INVERTED;
        invert_banks(c);
    }
    if (strcmp(pcb, "pagedcru") == 0) c->banks = TI_BANKS_CRU;
    if (strcmp(pcb, "minimem") == 0) c->minimem = true;
    if (strcmp(pcb, "mbx") == 0) {
        c->banks = TI_BANKS_MBX;
        c->mbx_ram = true;      // as DS994a has them: all the MBX carts but one have the RAM
    }
    return true;
bad:
    snprintf(err, 40, "THE .RPK DIDN'T UNPACK");
    return false;
}

// ---- .bin sets -------------------------------------------------------------------------
// path with the letter before ".bin" turned to `part` (keeping its case)
static void part_path(char *out, size_t max, const char *path, char part) {
    snprintf(out, max, "%s", path);
    const size_t n = strlen(out);
    if (n >= 5) out[n - 5] = islower((unsigned char)path[n - 5]) ? (char)tolower(part) : part;
}

static bool load_part(fs_t *fs, const char *path, char part, uint8_t *dst, uint32_t max, const tiload_mem_t *m,
                      uint32_t *got) {
    char p[260];
    fs_file_t f;
    part_path(p, sizeof p, path, part);
    *got = 0;
    if (!find(fs, p, &f) || !f.size) return false;
    if (!tiload_read_file(fs, &f, dst, max, m)) return false;
    *got = f.size < max ? (uint32_t)f.size : max;
    return true;
}

static uint32_t part_size(fs_t *fs, const char *path, char part) {
    char p[260];
    fs_file_t f;
    part_path(p, sizeof p, path, part);
    return find(fs, p, &f) ? (uint32_t)f.size : 0;
}

static bool load_bin(fs_t *fs, const char *path, const fs_file_t *f, const tiload_mem_t *m, ti_cart_t *c, char err[40]) {
    const size_t n = strlen(path);
    const char letter = n >= 5 ? (char)toupper((unsigned char)path[n - 5]) : 0;
    uint32_t got;
    if (letter == 'C' || letter == 'D' || letter == 'G' || letter == '0') {
        const uint32_t csize = part_size(fs, path, 'C'), dsize = part_size(fs, path, 'D');
        if (csize) {
            const uint32_t total = dsize ? (csize > 0x2000 ? csize : 0x2000) + 0x2000 : csize;
            uint8_t *p = tiload_cart_buffer(c, total, m);
            if (!p) {
                snprintf(err, 40, "CART TOO BIG (%luK)", (unsigned long)(total >> 10));
                return false;
            }
            if (!load_part(fs, path, 'C', p, c->size, m, &got)) goto bad;
            if (dsize && !load_part(fs, path, 'D', p + 0x2000, 0x2000, m, &got)) goto bad;
            c->banks = TI_BANKS_PLAIN;
        }
        load_part(fs, path, 'G', ti_grom + 0x6000, 0xA000, m, &got);
        load_part(fs, path, '0', ti_grom, 0x6000, m, &got);    // a set's own console GROMs
        return true;
    }
    // one file of banks: 8 as they are, 9 and 3 inverted; another name, as 8
    uint8_t *p = tiload_cart_buffer(c, (uint32_t)f->size, m);
    if (!p) {
        snprintf(err, 40, "CART TOO BIG (%luK)", (unsigned long)(f->size >> 10));
        return false;
    }
    if (!tiload_read_file(fs, f, p, c->size, m)) goto bad;
    c->banks = TI_BANKS_PLAIN;
    if (letter == '9' || letter == '3') {
        c->banks = TI_BANKS_INVERTED;
        invert_banks(c);
    }
    if (letter == '8' || letter == '9' || letter == '3') {
        load_part(fs, path, 'G', ti_grom + 0x6000, 0xA000, m, &got);
        load_part(fs, path, '0', ti_grom, 0x6000, m, &got);
    }
    return true;
bad:
    snprintf(err, 40, "A CART FILE DIDN'T READ");
    return false;
}

bool tiload_cart(fs_t *fs, const char *path, const fs_file_t *f, const tiload_mem_t *m, ti_cart_t *c, char err[40]) {
    memset(c, 0, sizeof *c);
    if (ends_with(path, ".ctg")) {
        if (f->size > m->scratch_max || !tiload_read_file(fs, f, m->scratch, m->scratch_max, m)) {
            snprintf(err, 40, "THE .CTG DIDN'T READ");
            return false;
        }
        return tictg_cart(m->scratch, (uint32_t)f->size, m, c, err);
    }
    if (ends_with(path, ".rpk")) {
        if (f->size > m->scratch_max) {
            snprintf(err, 40, "CART TOO BIG (%luK)", (unsigned long)(f->size >> 10));
            return false;
        }
        if (!tiload_read_file(fs, f, m->scratch, m->scratch_max, m)) {
            snprintf(err, 40, "THE .RPK DIDN'T READ");
            return false;
        }
        return load_rpk(m->scratch, (uint32_t)f->size, m, c, err);
    }
    return load_bin(fs, path, f, m, c, err);
}

// ---- the disk controller's ROM -----------------------------------------------------------
// TI's DSR, by its CRC: MAME's (fdc_dsr.u26 then .u27), and the 8K most
// other emulators have, which differs only at >5FF0->5FFF, where the
// FD1771's registers hide the ROM.
static bool dsr_ok(const uint8_t *dsr) {
    const uint32_t crc = cvl_crc(dsr, 0x2000);
    return crc == 0xDE1F2E25u || crc == 0x8F7DF93Fu;
}

static bool dsr_from_zip(const uint8_t *zip, uint32_t n, uint8_t *dsr) {
    swzip_entry_t e;
    int got = 0;
    char name[64];
    for (int i = 0; swzip_entry(zip, n, i, &e) && tiload_zip_name(zip, n, i, name, sizeof name); i++) {
        const char *base = strrchr(name, '/');
        base = base ? base + 1 : name;
        int half = -1;
        if (e.usize == 0x1000 && (e.crc == 0x693C6B6Eu || strcasecmp(base, "fdc_dsr.u26") == 0)) half = 0;
        if (e.usize == 0x1000 && (e.crc == 0x2C921087u || strcasecmp(base, "fdc_dsr.u27") == 0)) half = 1;
        if (e.usize == 0x2000 && (e.crc == 0xDE1F2E25u || e.crc == 0x8F7DF93Fu)) {
            if (swzip_read(&e, dsr)) return true;
            continue;
        }
        if (half >= 0 && swzip_read(&e, dsr + half * 0x1000)) got |= 1 << half;
    }
    return got == 3;
}

int tiload_disk_rom(fs_t *fs, const tiload_mem_t *m, uint8_t *dsr) {
    static const char *const dirs[] = {"/BIOS/", "/TI99/"};
    static const char *const names[] = {"ti-disk.ctg", "ti99_fdc.zip", "994aDISK.bin", "disk.bin"};
    bool seen = false;
    for (unsigned k = 0; k < sizeof names / sizeof names[0]; k++)
        for (unsigned d = 0; d < sizeof dirs / sizeof dirs[0]; d++) {
            char path[32];
            fs_file_t f;
            snprintf(path, sizeof path, "%s%s", dirs[d], names[k]);
            if (!find(fs, path, &f) || !f.size || f.size > 0x10000) continue;
            seen = true;
            if (!tiload_read_file(fs, &f, m->scratch, (uint32_t)f.size, m)) continue;
            const uint32_t n = (uint32_t)f.size;
            bool got;
            if (k == 0) got = tictg_dsr(m->scratch, n, m, dsr);
            else if (k == 1) got = dsr_from_zip(m->scratch, n, dsr);
            else got = n == 0x2000 && (memcpy(dsr, m->scratch, 0x2000), true);
            if (got && dsr_ok(dsr)) return 1;
        }
    return seen ? -1 : 0;
}
