// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// ti99_port.h -- what the TI-99/4A core in vendor/ds994a reaches for, on the
// cart. The core (DS994a's TMS9900 and TMS9901) includes this in place of
// its own platform headers. The chips the console already has are the
// ColecoVision's own: the TMS9918A video goes through lib/tms9918 (src/ti99.c
// mirrors it to the console), and the TMS9919 sound chip's bytes through
// lib/ay2sn onto the console's SN76489. The disk controller is src/tifdc.c.
// The peripherals this plugin leaves out (speech, SAMS, p-code, cassette)
// answer as if they weren't there.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int8_t s8;
typedef int16_t s16;
typedef int32_t s32;
typedef int64_t s64;
typedef uint8_t byte;
typedef uint16_t word;

// The DS's fast memories: nothing on the cart, where the whole plugin runs
// from SRAM.
#define ITCM_CODE
#define DTCM_DATA

// ---- the machine's settings, as the core reads them --------------------------------------
#define MACH_TYPE_NORMAL32K     0
#define MACH_TYPE_SAMS_1MB      1

#define CART_TYPE_NORMAL        0
#define CART_TYPE_SUPERCART     1
#define CART_TYPE_MINIMEM       2
#define CART_TYPE_MBX_NO_RAM    3
#define CART_TYPE_MBX_WITH_RAM  4
#define CART_TYPE_PAGEDCRU      5

struct Config_t {
    u8 memWipe;                 // 0: the scratchpad starts at zeros
    u8 RAMMirrors;              // 1: the scratchpad's four mirrors at >8000-83FF
    u8 machineType;             // MACH_TYPE_NORMAL32K: the 32K memory expansion, no SAMS
    u8 cartType;                // CART_TYPE_*
};
extern struct Config_t myConfig;

extern u8 *MemCART;             // the cartridge's ROM, banked at >6000
extern u32 MAX_CART_SIZE;       // its size (a power of two of 8K banks)

// ---- the video chip (src/ti99.c, on lib/tms9918) -----------------------------------------
u8 RdData9918(void);
u8 RdCtrl9918(void);
void WrData9918(u8 v);
void WrCtrl9918(u8 v);

// ---- the sound chip (src/ti99.c, on lib/ay2sn) -------------------------------------------
typedef struct { u8 unused; } SN76496;
extern SN76496 snti99;
void sn76496W(u8 v, SN76496 *chip);

// ---- left out: speech, SAMS, p-code, cassette (the disk is src/tifdc.c) -------------------
// With no speech synthesizer the bus floats high, which is how programs
// find it isn't there.
static inline u8 SpeechDataRead(void) { return 0xFF; }
static inline void SpeechDataWrite(u8 v) { (void)v; }

// The disk controller (src/tifdc.c): its registers and CRU bits. The
// core's trap at >40E8 for a disk emulator of its own isn't needed: the
// FD1771 under TI's DSR is emulated instead.
u8 ReadTICCRegister(u16 a);
void WriteTICCRegister(u16 a, u8 v);
static inline void HandleTICCSector(void) { }
void disk_cru_write(u16 a, u8 v);
u8 disk_cru_read(u16 a);

typedef struct { u8 *memoryPtr[16]; } SAMS_t;
extern SAMS_t theSAMS;          // never used: MemType never marks memory MF_SAMS8 without SAMS
static inline u16 SAMS_ReadBank(u16 a) { (void)a; return 0xFFFF; }
static inline void SAMS_WriteBank(u16 a, u16 v) { (void)a; (void)v; }
static inline void SAMS_cru_write(u16 a, u8 v) { (void)a; (void)v; }
static inline u8 SAMS_cru_read(u16 a) { (void)a; return 1; }

static inline u8 pcode_dsr_read(u16 a) { (void)a; return 0xFF; }
static inline void pcode_dsr_write(u16 a, u8 v) { (void)a; (void)v; }
static inline void pcode_cru_write(u16 a, u8 v) { (void)a; (void)v; }

static inline void cassette_cru_write(u8 pin, u8 v) { (void)pin; (void)v; }
static inline u8 cassette_read_bit(void) { return 0; }
