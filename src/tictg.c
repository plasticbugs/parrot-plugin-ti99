// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// tictg.c -- ti99sim's .ctg files: cartridges, and the disk controller's
// ROM (ti-disk.ctg). Written for this plugin from the format as ti99sim
// writes it (Marc Rousseau's TI-99/4A emulator, <https://www.mrousseau.org/programs/ti99sim/>);
// none of its code is in here.
//
//   80 bytes   "TI-99/4A Module - " and the title, then "\n\x1A", zeros after
//   1 byte     the version: 0x10 (banks packed by runs) or 0x20 (by LZW)
//   2 bytes    the CRU base, high byte first (a DSR's; 0 for a cartridge)
//   then each memory region until the file ends:
//     1 byte   which: 0-15 the CPU's 4K at >n000, 16-23 GROM's 8K at >(n-16)*2000
//     1 byte   its banks: version 1 the count, version 2 a power (n: 2^(n-1), 0: none)
//     each bank: 1 byte its type (1 RAM, 2 ROM, 3 RAM kept with a battery), and
//     for ROM its bytes:
//       version 1: runs, each a 16-bit count (low byte first): with bit 15
//                  set, one byte repeated that many times; without, that
//                  many bytes as they are
//       version 2: a 16-bit size (high byte first): with bit 15 set, that
//                  many bytes as they are; without, that many bytes of LZW
//                  (below)
//
// The LZW is the GIF/compress kind: codes read high bit first, 9 bits
// wide at the start and growing one bit when the next free code needs it,
// up to 15; 256 clears the table, 257 ends the data, and the first free
// code is 258.
//
// A cartridge's ROM at >6000 and >7000 switches banks as ti99sim's does: a
// write to >6000 + 2n picks bank n of both 4K halves (TI_BANKS_PLAIN here).
#include "tictg.h"

#include <stdio.h>
#include <string.h>

typedef struct {
    const uint8_t *p, *end;
    uint8_t ver;
    // LZW's table, in the PSRAM: each code's last byte, the code before it, its length
    uint8_t *last;
    uint16_t *prev, *len;
    uint32_t max_codes;
} ctg_t;

static bool lzw(ctg_t *c, const uint8_t *src, uint32_t n, uint8_t *out, uint32_t size) {
    uint32_t cur = 0, bits = 0, at = 0, pos = 0;
    uint32_t width = 9, mask = 511, next = 258, prefix = 0;
    uint8_t first = 0;
    for (;;) {
        while (bits < width) {
            if (at >= n) return false;
            cur = cur << 8 | src[at++];
            bits += 8;
        }
        bits -= width;
        const uint32_t code = (cur >> bits) & mask;
        if (code == 257) return true;
        if (code == 256) {
            width = 9, mask = 511, next = 258;
            while (bits < width) {
                if (at >= n) return false;
                cur = cur << 8 | src[at++];
                bits += 8;
            }
            bits -= width;
            prefix = (cur >> bits) & mask;
            if (prefix > 255 || pos >= size) return false;
            out[pos++] = first = (uint8_t)prefix;
            continue;
        }
        // the string for code; a code not in the table yet is the last
        // string and its own first byte
        uint32_t k = code, l;
        const bool fresh = code >= next;
        if (fresh) {
            if (code > next) return false;
            k = prefix;
        }
        l = k < 256 ? 1 : c->len[k];
        if (pos + l + fresh > size) return false;
        uint32_t p = pos + l - 1;
        while (k > 255) {
            out[p--] = c->last[k];
            k = c->prev[k];
        }
        out[p] = (uint8_t)k;
        if (fresh) out[pos + l] = first;
        pos += l + fresh;
        first = (uint8_t)k;
        if (next >= c->max_codes) return false;
        c->last[next] = first;
        c->prev[next] = (uint16_t)prefix;
        c->len[next] = (uint16_t)((prefix < 256 ? 1 : c->len[prefix]) + 1);
        next++;
        prefix = code;
        if (next > mask && width < 15) width++, mask = mask << 1 | 1;
    }
}

// one ROM bank's bytes into out (size of them); false if they don't unpack
static bool bank(ctg_t *c, uint8_t *out, uint32_t size) {
    if (c->ver == 0x10) {
        uint32_t pos = 0;
        while (pos < size) {
            if (c->end - c->p < 2) return false;
            const uint32_t tag = (uint32_t)c->p[0] | (uint32_t)c->p[1] << 8;
            const uint32_t n = tag & 0x7FFF;
            c->p += 2;
            if (!n || pos + n > size) return false;
            if (tag & 0x8000) {
                if (c->p >= c->end) return false;
                memset(out + pos, *c->p++, n);
            } else {
                if ((uint32_t)(c->end - c->p) < n) return false;
                memcpy(out + pos, c->p, n);
                c->p += n;
            }
            pos += n;
        }
        return true;
    }
    if (c->end - c->p < 2) return false;
    const uint32_t tag = (uint32_t)c->p[0] << 8 | c->p[1], n = tag & 0x7FFF;
    c->p += 2;
    if ((uint32_t)(c->end - c->p) < n) return false;
    const uint8_t *src = c->p;
    c->p += n;
    if (tag & 0x8000) {
        memcpy(out, src, n < size ? n : size);
        return true;
    }
    memset(out, 0, size);
    return lzw(c, src, n, out, size);
}

// Each region of the file, through fn(region, its banks, the bank's
// number, its type): fn returns where that ROM bank's bytes go (NULL: they
// are passed over). false if the file isn't a .ctg or doesn't unpack.
typedef uint8_t *(*region_fn)(void *ctx, int region, int banks, int k, int type);

static bool walk(const uint8_t *file, uint32_t n, const tiload_mem_t *m, region_fn fn, void *ctx, uint16_t *cru) {
    static const char banner[] = "TI-99/4A Module - ";
    if (n < 83 || memcmp(file, banner, sizeof banner - 1) != 0) return false;
    ctg_t c = {file + 83, file + n, file[80], NULL, NULL, NULL, 0};
    c.ver &= 0xF0;
    if (c.ver != 0x10 && c.ver != 0x20) return false;
    if (cru) *cru = (uint16_t)(file[81] << 8 | file[82]);
    // the LZW table: one code for each byte out at most, past the 258
    c.max_codes = 258 + 0x2000;
    c.last = m->work;
    c.prev = (uint16_t *)(m->work + 0x4000);
    c.len = (uint16_t *)(m->work + 0x8000);
    uint8_t *skip = m->work + 0x10000;     // a bank nobody wants
    while (c.p < c.end) {
        const int region = *c.p++;
        if (region >= 24 || c.p >= c.end) return false;
        int banks = *c.p++;
        if (c.ver == 0x20) banks = banks ? 1 << (banks - 1) : 0;
        const uint32_t size = region < 16 ? 0x1000 : 0x2000;
        for (int k = 0; k < banks; k++) {
            if (c.p >= c.end) return false;
            const int type = *c.p++;
            uint8_t *dst = fn(ctx, region, banks, k, type);
            if (type == 2 && !bank(&c, dst ? dst : skip, size)) return false;
        }
    }
    return true;
}

// ---- a cartridge -------------------------------------------------------------------------
typedef struct {
    ti_cart_t *c;
    int rom_banks;              // 8K banks: the most of the regions at >6000 and >7000
    bool ram7;                  // RAM at >7000 (Mini Memory)
} cart_ctx_t;

static uint8_t *count(void *ctx, int region, int banks, int k, int type) {
    cart_ctx_t *x = ctx;
    (void)k;
    if ((region == 6 || region == 7) && type == 2 && banks > x->rom_banks) x->rom_banks = banks;
    if (region == 7 && type != 2) x->ram7 = true;
    return NULL;
}

static uint8_t *place(void *ctx, int region, int banks, int k, int type) {
    cart_ctx_t *x = ctx;
    (void)banks;
    if (type != 2) return NULL;
    if ((region == 6 || region == 7) && x->c->rom) {
        // bank k of each 4K half is in the cart's 8K bank k
        return x->c->rom + (uint32_t)k * 0x2000 + (region == 7 ? 0x1000 : 0);
    }
    if (region >= 16 && k == 0) return ti_grom + (uint32_t)(region - 16) * 0x2000;
    return NULL;
}

bool tictg_cart(const uint8_t *file, uint32_t n, const tiload_mem_t *m, ti_cart_t *c, char err[40]) {
    cart_ctx_t x = {c, 0, false};
    uint16_t cru = 0;
    if (!walk(file, n, m, count, &x, &cru)) {
        snprintf(err, 40, "NOT A TI99SIM .CTG");
        return false;
    }
    if (cru) {
        snprintf(err, 40, "A DEVICE'S ROM, NOT A CART");
        return false;
    }
    if (x.rom_banks) {
        if (!tiload_cart_buffer(c, (uint32_t)x.rom_banks * 0x2000, m)) {
            snprintf(err, 40, "CART TOO BIG (%dK)", x.rom_banks * 8);
            return false;
        }
        c->banks = TI_BANKS_PLAIN;
    }
    if (!walk(file, n, m, place, &x, NULL)) {
        snprintf(err, 40, "THE .CTG DIDN'T UNPACK");
        return false;
    }
    // banks up to the next power of two are the first ones again
    if (c->rom) {
        const uint32_t nb = c->size / 0x2000;
        for (uint32_t b = (uint32_t)x.rom_banks; b < nb; b++)
            memcpy(c->rom + b * 0x2000, c->rom + (b % (uint32_t)x.rom_banks) * 0x2000, 0x2000);
    }
    if (x.ram7 && c->rom) c->minimem = true;
    return true;
}

// ---- a DSR (ti-disk.ctg) ---------------------------------------------------------------
static uint8_t *dsr_place(void *ctx, int region, int banks, int k, int type) {
    (void)banks;
    if (type != 2 || k != 0 || (region != 4 && region != 5)) return NULL;
    return (uint8_t *)ctx + (region - 4) * 0x1000;
}

bool tictg_dsr(const uint8_t *file, uint32_t n, const tiload_mem_t *m, uint8_t *dsr) {
    uint16_t cru = 0;
    memset(dsr, 0xFF, 0x2000);
    return walk(file, n, m, dsr_place, dsr, &cru) && cru == 0x1100;
}
