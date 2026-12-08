// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// ti99.c -- see ti99.h. The board around DS994a's TMS9900 and TMS9901: the
// memories, the cartridge, the video and sound chips on the kit's libs, and
// a frame.
#include "ti99.h"

#include <string.h>

#include "ay2sn/ay2sn.h"
#include "tifdc.h"
#include "ti99_port.h"
#include "tms9900.h"
#include "tms9901.h"

uint8_t ti_cpu[0x10000] __attribute__((aligned(4)));
uint8_t ti_grom[0x10000] __attribute__((aligned(4)));
tms_t ti_vdp;
mirror_t ti_mirror;

struct Config_t myConfig;
SN76496 snti99;
SAMS_t theSAMS;
bool ti_muted;

static ay2sn_sn_t sn;           // the TI's sound chip as the program wrote it
static ay2sn_t snd;             // the console's, as the lists leave it
static uint32_t next_f;         // the CPU cycle the next frame's F comes at (counted from this frame's)

// ---- the video chip ------------------------------------------------------------------------
// Its INT goes to the 9901's INT2 (CRU bit 2), and from there, when the 9901
// lets it, to the TMS9900's interrupt at level 1. It is a level: F set and
// R1's interrupt bit on, cleared by the status read in the console's ISR.
static void vdp_int(void) {
    if (tms_irq(&ti_vdp)) TMS9901_RaiseVDPInterrupt();
    else TMS9901_ClearVDPInterrupt();
}

u8 RdData9918(void) { return tms_read_data(&ti_vdp); }
u8 RdCtrl9918(void) {
    const u8 s = tms_read_status(&ti_vdp);
    vdp_int();
    return s;
}
void WrData9918(u8 v) { tms_write_data(&ti_vdp, v); }
void WrCtrl9918(u8 v) {
    tms_write_ctrl(&ti_vdp, v);
    vdp_int();
}

// The picture lines the chip has drawn by now (lib/tms9918's beam): line y's
// sprites are looked at (193 - y) lines before F, as tms_lines_by() has it
// for the Z80, here in the TMS9900's 191 cycles a line.
static int beam(void *ctx) {
    (void)ctx;
    const int32_t d = (int32_t)(tms9900.cycles - (next_f - 193u * TI_LINE_CYCLES));
    if (d < 0) return 0;
    if (d >= 191 * TI_LINE_CYCLES) return 192;
    return d / TI_LINE_CYCLES + 1;
}

// ---- the sound chip --------------------------------------------------------------------------
// The TMS9919 (SN94624) at 3,579,545 Hz / 32 a tone step, as the console's
// SN76489: the same registers, the same pitches.
void sn76496W(u8 v, SN76496 *chip) {
    (void)chip;
    ay2sn_sn_write(&sn, v);
}

// ---- the machine -------------------------------------------------------------------------
void ti_power_on(void) {
    memset(&myConfig, 0, sizeof myConfig);
    myConfig.RAMMirrors = 1;
    myConfig.machineType = MACH_TYPE_NORMAL32K;
    myConfig.cartType = CART_TYPE_NORMAL;
    MemCPU = ti_cpu;
    MemGROM = ti_grom;
    MemCART = NULL;
    MAX_CART_SIZE = 0;
    MemSuperCartRAM = NULL;
    TMS9900_Reset();            // the memory map, memory as at power on (all 0xFF where nothing is), the 9901
    tifdc_reset();              // the disk controller, if there's one, with its DSR off
    tms_reset(&ti_vdp);
    ti_vdp.beam = beam;
    mirror_reset(&ti_mirror);
    ti_mirror.start_t = 660;    // parrotcart_frames(... CONTROLLER2)
    ay2sn_sn_reset(&sn);
    static const uint8_t quiet[4] = {0x9F, 0xBF, 0xDF, 0xFF};
    for (int i = 0; i < 4; i++) ay2sn_sn_write(&sn, quiet[i]);
    ay2sn_reset(&snd);
    next_f = 0;
}

void ti_set_cart(const ti_cart_t *c) {
    myConfig.cartType = CART_TYPE_NORMAL;
    if (c->super_ram) {
        // 32K of RAM in four 8K banks, by CRU (the core's cart_cru_write()):
        // the one at >6000 is ti_cpu's, the others wait in super_ram
        myConfig.cartType = CART_TYPE_SUPERCART;
        MemSuperCartRAM = c->super_ram;
        memset(MemSuperCartRAM, 0x00, 0x8000);
        for (uint32_t a = 0x6000; a < 0x8000; a += 16) MemType[a >> 4] = MF_RAM8;
        memset(ti_cpu + 0x6000, 0x00, 0x2000);
        return;
    }
    if (!c->rom) {
        // nothing in the slot: it reads 0xFF, and a write there (a bank
        // switch) points back at the same 0xFFs
        MemCART = ti_cpu + 0x6000;
        MAX_CART_SIZE = 0x2000;
        tms9900.bankMask = 0;
        tms9900.bankOffset = 0;
        tms9900.cartBankPtr = MemCART;
        return;
    }
    MemCART = c->rom;
    MAX_CART_SIZE = c->size;
    const uint32_t banks = c->size / 0x2000;
    tms9900.bankMask = banks ? BankMasks[banks - 1] : 0;
    tms9900.bankOffset = 0;
    tms9900.cartBankPtr = MemCART;
    memcpy(ti_cpu + 0x6000, MemCART, 0x2000);
    if (c->banks == TI_BANKS_CRU) myConfig.cartType = CART_TYPE_PAGEDCRU;
    if (c->minimem) {
        myConfig.cartType = CART_TYPE_MINIMEM;
        for (uint32_t a = 0x7000; a < 0x8000; a += 16) MemType[a >> 4] = MF_RAM8;
        memset(ti_cpu + 0x7000, 0x00, 0x1000);
    }
    if (c->banks == TI_BANKS_MBX) {
        myConfig.cartType = c->mbx_ram ? CART_TYPE_MBX_WITH_RAM : CART_TYPE_MBX_NO_RAM;
        for (uint32_t a = 0x6000; a < 0x7000; a += 16) MemType[a >> 4] = MF_CART_NB;
        for (uint32_t a = 0x7000; a < 0x8000; a += 16) MemType[a >> 4] = MF_CART;
        if (c->mbx_ram) {
            for (uint32_t a = 0x6C00; a < 0x7000; a += 16) MemType[a >> 4] = MF_RAM8;
            memset(ti_cpu + 0x6C00, 0x00, 0x400);
        }
        MemType[0x6FFE >> 4] = MF_MBX;
        WriteBankMBX(0);
    }
}

void ti_start(void) {
    TMS9900_Kickoff();
}

void ti_frame(void) {
    // The cycles counted from this frame's F: the core's line loop compares
    // them as plain 32-bit numbers, which would wrap after 24 minutes. The
    // 9901's timer counts from a cycle too.
    const uint32_t f = next_f;
    tms9900.cycles -= f;
    tms9901.TimerLoadCycle -= f;
    next_f = TI_FRAME_CYCLES;
    // F now, then 262 lines: 69 to the picture, its 192, and one more,
    // the beam working out each line's sprites as the CPU gets there
    tms_vblank(&ti_vdp);
    vdp_int();
    tifdc_frame();
    for (int line = 0; line < TI_LINES; line++) {
        if (tms9900.accurateEmuFlags) TMS9900_RunAccurate();
        else TMS9900_Run();
    }
}

size_t ti_list(uint8_t *list) {
    ay2sn_voice_t v[3];
    ay2sn_noise_t noise;
    ay2sn_sn_in(&sn, v, &noise);
    if (ti_muted) {
        for (int i = 0; i < 3; i++) v[i].att = 15;
        noise.att = 15;
    }
    const ay2sn_in_t in = {NULL, 0, v, 3, &noise};
    uint8_t psg[AY2SN_OUT_MAX];
    const int n = ay2sn_frame(&snd, &in, psg);
    return mirror_frame(&ti_mirror, &ti_vdp, psg, n, list);
}

// ---- the keyboard and joysticks ----------------------------------------------------------
void ti_keys_clear(void) { TMS9901_ClearJoyKeyData(); }
void ti_key(int k) {
    if (k > TMS_KEY_NONE && k < TMS_KEY_MAX) tms9901.Keyboard[k] = 1;
}
void ti_alpha_lock(bool down) { tms9901.CapsLock = down; }

uint32_t ti_cycles(void) { return tms9900.cycles; }
