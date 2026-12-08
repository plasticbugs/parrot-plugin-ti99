// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// tifdc.c -- see tifdc.h. The FD1771 as the TI's disk card wires it:
//
//   CRU >1100, bits written: 0 the DSR ROM on, 1 the motor's one-shot,
//     2 wait states, 3 head load, 4-6 DSK1-DSK3 selected, 7 side 1
//   bits read: 0 head loaded, 1-3 the drives selected, 4 motor on,
//     5 0, 6 1, 7 side 1
//   >5FF0 status  >5FF2 track  >5FF4 sector  >5FF6 data      (reads)
//   >5FF8 command >5FFA track  >5FFC sector  >5FFE data      (writes)
//
// The chip's data lines are inverted, so the TI reads and writes each
// register's complement. With the card's wait states, the TI stops on a
// data register until the chip has the byte; here the byte is always
// there, so no waiting is needed.
#include "tifdc.h"

#include <string.h>

#include "ti99.h"
#include "ti99_port.h"
#include "tms9900.h"

tifdc_drive_t tifdc_drive[TIFDC_DRIVES];

// status bits
#define S_NOTREADY 0x80
#define S_PROTECT  0x40
#define S_HEAD     0x20
#define S_SEEKERR  0x10     // type I; record not found for II and III
#define S_TRACK0   0x04     // type I; lost data for II and III
#define S_INDEX    0x02     // type I; data request for II and III
#define S_DRQ      0x02
#define S_BUSY     0x01

enum { X_NONE, X_READ, X_WRITE, X_TRACK };

static struct {
    const uint8_t *rom;
    bool rom_on;
    uint8_t cru;                // bits 0-7 as last written
    uint8_t track, sector, data;
    uint8_t status;             // type II/III's, or type I's flags (seek error, head)
    bool type1;                 // the last command was a type I (or a forced interrupt)
    int8_t dir;                 // a step's direction
    uint8_t head[TIFDC_DRIVES]; // where each drive's head is
    uint8_t xfer;               // X_*
    uint8_t *ptr;               // the bytes being read or written
    uint16_t left;
    int xdrive;
    uint32_t xsector;
    uint8_t id[6];              // a Read Address's bytes
    // a Write Track: the ID field being read out of what the TI writes
    uint8_t wt_state, wt_n, wt_id[4];
    bool dd;                    // the DSR has the double-density patch
    uint32_t frames;
} f;

void tifdc_set_rom(const uint8_t *rom) { f.rom = rom; }
bool tifdc_present(void) { return f.rom != NULL; }
void tifdc_frame(void) { f.frames++; }

static int selected(void) {
    for (int d = 0; d < TIFDC_DRIVES; d++)
        if (f.cru & (0x10 << d)) return d;
    return -1;
}

static tifdc_drive_t *disk(void) {
    const int d = selected();
    return d >= 0 && tifdc_drive[d].image ? &tifdc_drive[d] : NULL;
}

// ---- the DSR in the TI's memory -------------------------------------------------------
// The DSR's sector routine (>4110) turns a logical sector into a track and a
// sector by 9 a track and 720 a disk. For a 360K disk it gets 18 and 1440:
// limit, side 1's start, its last sector, the division (by >547C, a >0012
// in the ROM) and the last sector on a track.
static const struct { uint16_t at, sd, dd; } dd_patch[] = {
    {0x411A, 0x02D0, 0x05A0}, {0x4120, 0x0168, 0x02D0}, {0x4126, 0xFD31, 0xFA61},
    {0x412E, 0x4632, 0x547C}, {0x4132, 0xFFF8, 0xFFEF}, {0x414C, 0x4632, 0x547C},
};

// the patch only goes on the DSR whose words are where they should be
static bool dd_fits(void) {
    for (unsigned i = 0; i < sizeof dd_patch / sizeof dd_patch[0]; i++) {
        const uint8_t *p = f.rom + (dd_patch[i].at - 0x4000);
        if ((p[0] << 8 | p[1]) != dd_patch[i].sd) return false;
    }
    return f.rom[0x547C - 0x4000] == 0x00 && f.rom[0x547D - 0x4000] == 0x12;
}

static void map_rom(void) {
    if (f.rom_on && f.rom) {
        memcpy(ti_cpu + 0x4000, f.rom, 0x2000);
        if (f.dd)
            for (unsigned i = 0; i < sizeof dd_patch / sizeof dd_patch[0]; i++) {
                ti_cpu[dd_patch[i].at] = (uint8_t)(dd_patch[i].dd >> 8);
                ti_cpu[dd_patch[i].at + 1] = (uint8_t)dd_patch[i].dd;
            }
        MemType[0x5FF0 >> 4] = MF_DISK;
    } else {
        memset(ti_cpu + 0x4000, 0xFF, 0x2000);
        MemType[0x5FF0 >> 4] = MF_PERIF;
    }
}

void tifdc_changed(void) {
    bool dd = false;
    for (int d = 0; d < TIFDC_DRIVES; d++)
        if (tifdc_drive[d].image && tifdc_drive[d].sectors > TIFDC_SD_SECTORS) dd = true;
    if (dd && !(f.rom && dd_fits())) dd = false;
    if (dd != f.dd) {
        f.dd = dd;
        if (f.rom_on) map_rom();
    }
}

void tifdc_reset(void) {
    const uint8_t *rom = f.rom;
    memset(&f, 0, sizeof f);
    f.rom = rom;
    f.type1 = true;
    f.dir = 1;
    tifdc_changed();
    map_rom();
}

// ---- where a sector is -----------------------------------------------------------------
// The logical sector the DSR meant by this track, side and sector (its
// sums, the other way), or -1 if there is none.
static int32_t logical(int t, int side, int s) {
    const int spt = f.dd ? 18 : 9, last = f.dd ? 1439 : 719;
    if (s >= spt) return -1;
    return side ? last - (spt * t + spt - 1 - s) : spt * t + s;
}

// ---- the chip -------------------------------------------------------------------------
static uint8_t status(void) {
    tifdc_drive_t *dk = disk();
    uint8_t s = f.status;
    if (!dk) s |= S_NOTREADY;
    if (f.type1) {
        const int d = selected();
        if (dk && dk->protect) s |= S_PROTECT;
        if (d >= 0 && f.head[d] == 0) s |= S_TRACK0;
        if (dk && f.frames % 12 == 0) s |= S_INDEX;     // 300 turns a minute
    } else if (f.xfer != X_NONE) {
        s |= S_BUSY | S_DRQ;
    }
    return s;
}

static void done(uint8_t s) {
    f.xfer = X_NONE;
    f.status = s;
}

static void mark(int d, uint32_t n) {
    tifdc_drive[d].dirty[n >> 3] |= (uint8_t)(1u << (n & 7));
    tifdc_drive[d].dirty_any = true;
}

// A Write Track's bytes: the ID fields (>FE then track, side, sector,
// length) and the data after each (>FB, and the sector's bytes) go to the
// image. >F7 writes the CRC: nothing here.
static void write_track_byte(uint8_t v) {
    if (f.wt_state == 0) {
        if (v == 0xFE) f.wt_state = 1, f.wt_n = 0;
        else if (v >= 0xF8 && v <= 0xFB && f.wt_n == 4) {
            // the data for the last ID: its sector by the side and track it was
            // written on, and the ID's sector number (the DSR's own 9 a track)
            const int d = f.xdrive;
            const int t = f.head[d], side = (f.cru & 0x80) != 0, s = f.wt_id[2];
            const int32_t n = s < 9 ? (side ? 719 - (9 * t + 8 - s) : 9 * t + s) : -1;
            f.wt_n = 0;
            if (n >= 0 && (uint32_t)n < tifdc_drive[d].sectors) {
                f.ptr = tifdc_drive[d].image + (uint32_t)n * 256;
                f.xsector = (uint32_t)n;
                f.wt_state = 2;
                f.left = 256;
            }
        }
    } else if (f.wt_state == 1) {
        f.wt_id[f.wt_n++] = v;
        if (f.wt_n == 4) f.wt_state = 0;
    } else {
        *f.ptr++ = v;
        if (--f.left == 0) {
            // marked once all of it is there: a frame's write-back may come
            // in the middle of a track
            f.wt_state = 0;
            mark(f.xdrive, f.xsector);
        }
    }
}

static uint16_t crc16(const uint8_t *p, int n, uint16_t c) {
    while (n--) {
        c ^= (uint16_t)(*p++ << 8);
        for (int k = 0; k < 8; k++) c = (uint16_t)(c & 0x8000 ? c << 1 ^ 0x1021 : c << 1);
    }
    return c;
}

static void command(uint8_t c) {
    const int d = selected();
    tifdc_drive_t *dk = disk();
    if ((c & 0xF0) == 0xD0) {                           // Force Interrupt
        f.xfer = X_NONE;
        f.type1 = true;
        f.status &= S_HEAD;
        return;
    }
    if (f.xfer == X_TRACK) f.xfer = X_NONE;
    if (!(c & 0x80)) {                                  // type I: Restore, Seek, Step
        f.type1 = true;
        f.status = c & 0x08 ? S_HEAD : 0;
        int head = d >= 0 ? f.head[d] : 0;
        if (c < 0x10) {
            f.track = 0;
            head = 0;
        } else if (c < 0x20) {
            head += f.data - f.track;
            f.track = f.data;
        } else {
            if (c >= 0x40) f.dir = c < 0x60 ? 1 : -1;
            head += f.dir;
            if (c & 0x10) f.track = (uint8_t)(f.track + f.dir);
        }
        if (head < 0) head = 0;
        if (head > 0x7F) head = 0x7F;
        if (d >= 0) f.head[d] = (uint8_t)head;
        // Verify: an ID on this track, with the track register's number
        if ((c & 0x04) && (!dk || f.track != head)) f.status |= S_SEEKERR;
        return;
    }
    f.type1 = false;
    f.status = 0;
    if (!dk) return;                                    // not ready
    const int side = (f.cru & 0x80) != 0, head = f.head[d];
    f.xdrive = d;
    if ((c & 0xE0) == 0x80 || (c & 0xE0) == 0xA0) {     // Read Sector, Write Sector
        const int32_t n = f.track == head ? logical(head, side, f.sector) : -1;
        if (n < 0 || (uint32_t)n >= dk->sectors) return done(S_SEEKERR);
        if ((c & 0x20) && dk->protect) return done(S_PROTECT);
        f.ptr = dk->image + (uint32_t)n * 256;
        f.xsector = (uint32_t)n;
        f.left = 256;
        f.xfer = c & 0x20 ? X_WRITE : X_READ;
    } else if ((c & 0xF0) == 0xC0) {                    // Read Address: the next ID under the head
        static const uint8_t fe = 0xFE;
        f.id[0] = (uint8_t)head;
        f.id[1] = (uint8_t)side;
        f.id[2] = (uint8_t)(f.frames % 9);
        f.id[3] = 1;
        const uint16_t crc = crc16(f.id, 4, crc16(&fe, 1, 0xFFFF));
        f.id[4] = (uint8_t)(crc >> 8);
        f.id[5] = (uint8_t)crc;
        f.ptr = f.id;
        f.left = 6;
        f.xfer = X_READ;
        f.sector = (uint8_t)head;
    } else if ((c & 0xF0) == 0xF0) {                    // Write Track (formatting)
        if (dk->protect) return done(S_PROTECT);
        f.xfer = X_TRACK;
        f.wt_state = 0;
        f.wt_n = 0;
    }
    // Read Track: nothing to read
}

uint8_t ReadTICCRegister(uint16_t a) {
    if (a & 1 || (a & 0x000F) >= 8) return ti_cpu[a];
    uint8_t v;
    switch ((a >> 1) & 3) {
    case 0:
        v = status();
        if (f.xfer == X_TRACK) done(0);                 // the TI waits for the track's end: it's there
        break;
    case 1: v = f.track; break;
    case 2: v = f.sector; break;
    default:
        if (f.xfer == X_READ) {
            v = f.data = *f.ptr++;
            if (--f.left == 0) done(0);
        } else {
            v = f.data;
        }
        break;
    }
    return (uint8_t)~v;
}

void WriteTICCRegister(uint16_t a, uint8_t v) {
    if (a & 1 || (a & 0x000F) < 8) return;
    v = (uint8_t)~v;
    switch ((a >> 1) & 3) {
    case 0: command(v); break;
    case 1: f.track = v; break;
    case 2: f.sector = v; break;
    default:
        f.data = v;
        if (f.xfer == X_WRITE) {
            *f.ptr++ = v;
            if (--f.left == 0) {
                mark(f.xdrive, f.xsector);
                done(0);
            }
        } else if (f.xfer == X_TRACK) {
            write_track_byte(v);
        }
        break;
    }
}

// ---- the CRU -----------------------------------------------------------------------------
void disk_cru_write(uint16_t a, uint8_t v) {
    if (!f.rom) return;
    const int bit = a & 7;
    const uint8_t was = f.cru;
    f.cru = (uint8_t)(v ? f.cru | 1u << bit : f.cru & ~(1u << bit));
    if (bit == 0 && ((was ^ f.cru) & 1)) {
        f.rom_on = v != 0;
        map_rom();
    }
}

uint8_t disk_cru_read(uint16_t a) {
    if (!f.rom) return 1;
    switch (a & 7) {
    case 0: return (f.cru & 0x08) != 0;                 // the head is loaded when the TI says so
    case 1: case 2: case 3: return (f.cru >> (3 + (a & 7))) & 1;
    case 4: return 1;                                   // the motor runs
    case 5: return 0;
    case 6: return 1;
    default: return (f.cru >> 7) & 1;
    }
}
