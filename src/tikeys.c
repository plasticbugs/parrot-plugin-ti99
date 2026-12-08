// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// tikeys.c -- see tikeys.h. The TI reads its keyboard as a matrix through
// the 9901; this sets the matrix for each frame from what is held.
#include "tikeys.h"

#include <string.h>

#include "cvinput.h"
#include "ti99.h"
#include "tms9901.h"

// the TI's modifiers, as bits
enum { M_SHIFT = 1, M_CTRL = 2, M_FCTN = 4 };

typedef struct {
    uint8_t key;        // TMS_KEY_*
    uint8_t mods;       // M_*: forced (exact) or the PC's at the press
    bool exact;         // the TI wants exactly these modifiers: the PC's held ones are left off
} combo_t;

// The TI has no buffer for its keyboard: it looks at the keys when its
// program asks (KSCAN), and a key that went down and up while it was busy
// (TI BASIC after ENTER, for a third of a second) never typed. So the keys
// typed wait in a queue and go into the matrix one at a time: each stays
// down until the TI has looked at the whole keyboard twice (the 9901
// counts its sweeps), then up until it has looked once more. A key still
// held then stays down, and repeats as the TI repeats it, until it is let
// go or another is typed. A program that reads the keys some other way
// gets each one for half a second at most.
#define QUEUE 16
#define DOWN_SWEEPS 2
#define DOWN_MIN 2          // frames
#define DOWN_MAX 30
#define GAP_MAX 6
typedef struct {
    uint8_t usage;
    combo_t c;
    bool held;              // not let go yet
} typed_t;
static typed_t queue[QUEUE];
static int q_head, q_len;
static typed_t cur;
static enum { K_IDLE, K_DOWN, K_HELD, K_GAP } phase;
static uint8_t sweeps0, frames;

static uint8_t pc_mods;        // M_* the PC's modifier keys hold now
static bool alpha = true;      // ALPHA LOCK down: the TI's capitals, as it's usually left

void tikeys_reset(void) {
    q_head = q_len = 0;
    phase = K_IDLE;
    pc_mods = 0;
    alpha = true;
}

bool tikeys_alpha_lock(void) { return alpha; }

static combo_t plain(uint8_t key) { return (combo_t){key, 0, false}; }
static combo_t with(uint8_t key, uint8_t mods) { return (combo_t){key, mods, true}; }

// The TI combination for a PC key (its HID usage), Shift held or not.
// TMS_KEY_NONE: none.
static combo_t map(uint8_t u, bool shift) {
    static const uint8_t digit[10] = {TMS_KEY_1, TMS_KEY_2, TMS_KEY_3, TMS_KEY_4, TMS_KEY_5,
                                      TMS_KEY_6, TMS_KEY_7, TMS_KEY_8, TMS_KEY_9, TMS_KEY_0};
    if (u >= 0x04 && u <= 0x1D) return plain((uint8_t)(TMS_KEY_A + (u - 0x04)));
    if (u >= 0x1E && u <= 0x27) return plain(digit[u - 0x1E]);         // the TI's shifted digits are a PC's
    if (u >= 0x59 && u <= 0x62) return with(digit[u - 0x59], 0);       // keypad 1-9, 0
    if (u >= 0x3A && u <= 0x42) return with(digit[u - 0x3A], M_FCTN);  // F1-F9: FCTN 1-9
    switch (u) {
    case 0x28: case 0x58: return plain(TMS_KEY_ENTER);
    case 0x2C: return plain(TMS_KEY_SPACE);
    case 0x29: return with(TMS_KEY_9, M_FCTN);                          // Esc: BACK
    case 0x2A: return with(TMS_KEY_S, M_FCTN);                          // Backspace: left
    case 0x2D: return shift ? with(TMS_KEY_U, M_FCTN) : with(TMS_KEY_SLASH, M_SHIFT);   // _ -
    case 0x2E: return plain(TMS_KEY_EQUALS);                            // = +
    case 0x2F: return with(shift ? TMS_KEY_F : TMS_KEY_R, M_FCTN);      // { [
    case 0x30: return with(shift ? TMS_KEY_G : TMS_KEY_T, M_FCTN);      // } ]
    case 0x31: return with(shift ? TMS_KEY_A : TMS_KEY_Z, M_FCTN);      // | backslash
    case 0x33: return plain(TMS_KEY_SEMI);                              // ; :
    case 0x34: return with(shift ? TMS_KEY_P : TMS_KEY_O, M_FCTN);      // " '
    case 0x35: return with(shift ? TMS_KEY_W : TMS_KEY_C, M_FCTN);      // ~ `
    case 0x36: return plain(TMS_KEY_COMMA);                             // , <
    case 0x37: return plain(TMS_KEY_PERIOD);                            // . >
    case 0x38: return shift ? with(TMS_KEY_I, M_FCTN) : plain(TMS_KEY_SLASH);           // ? /
    case 0x43: return with(TMS_KEY_EQUALS, M_FCTN);                     // F10: QUIT
    case 0x49: return with(TMS_KEY_2, M_FCTN);                          // Insert: INS
    case 0x4C: return with(TMS_KEY_1, M_FCTN);                          // Delete: DEL
    case 0x4F: return with(TMS_KEY_D, M_FCTN);                          // the arrows
    case 0x50: return with(TMS_KEY_S, M_FCTN);
    case 0x51: return with(TMS_KEY_X, M_FCTN);
    case 0x52: return with(TMS_KEY_E, M_FCTN);
    case 0x54: return with(TMS_KEY_SLASH, 0);                           // the keypad's / * - + .
    case 0x55: return with(TMS_KEY_8, M_SHIFT);
    case 0x56: return with(TMS_KEY_SLASH, M_SHIFT);
    case 0x57: return with(TMS_KEY_EQUALS, M_SHIFT);
    case 0x63: return with(TMS_KEY_PERIOD, 0);
    default: return plain(TMS_KEY_NONE);
    }
}

static uint8_t mods_of(uint8_t hid) {
    return (uint8_t)((hid & CVKEY_SHIFT ? M_SHIFT : 0) | (hid & CVKEY_CTRL ? M_CTRL : 0) |
                     (hid & CVKEY_ALT ? M_FCTN : 0));
}

void tikeys_usb(const cvkey_t *k) {
    pc_mods = mods_of(k->mods);
    if (k->usage >= 0xE0) return;                       // the modifiers: pc_mods has them
    if (k->usage == 0x39) {                             // Caps Lock: ALPHA LOCK, a key that stays down
        if (k->down) alpha = !alpha;
        return;
    }
    if (!k->down) {
        if (cur.usage == k->usage) cur.held = false;
        for (int i = 0; i < q_len; i++)
            if (queue[(q_head + i) % QUEUE].usage == k->usage) queue[(q_head + i) % QUEUE].held = false;
        return;
    }
    combo_t c = map(k->usage, pc_mods & M_SHIFT);
    if (c.key == TMS_KEY_NONE || q_len == QUEUE) return;
    if (!c.exact) c.mods = pc_mods;
    queue[(q_head + q_len++) % QUEUE] = (typed_t){k->usage, c, true};
}

bool tikeys_type(char ch) {
    combo_t c;
    if (ch >= 'A' && ch <= 'Z') c = plain((uint8_t)(TMS_KEY_A + (ch - 'A')));
    else if (ch >= '1' && ch <= '9') c = plain((uint8_t)(TMS_KEY_1 + (ch - '1')));
    else {
        switch (ch) {
        case '0': c = plain(TMS_KEY_0); break;
        case ' ': c = plain(TMS_KEY_SPACE); break;
        case '\r': c = plain(TMS_KEY_ENTER); break;
        case '.': c = plain(TMS_KEY_PERIOD); break;
        case ',': c = plain(TMS_KEY_COMMA); break;
        case '/': c = plain(TMS_KEY_SLASH); break;
        case '-': c = with(TMS_KEY_SLASH, M_SHIFT); break;
        case ':': c = with(TMS_KEY_SEMI, M_SHIFT); break;
        case '"': c = with(TMS_KEY_P, M_FCTN); break;
        default: return true;           // nothing to type
        }
    }
    if (q_len == QUEUE) return false;
    queue[(q_head + q_len++) % QUEUE] = (typed_t){0, with(c.key, c.mods), false};
    return true;
}

bool tikeys_busy(void) { return q_len || phase != K_IDLE; }

// the typed keys, a frame on: true while one is in the matrix
static bool typing(void) {
    const uint8_t sweeps = tms9901.KeySweeps;
    frames++;
    if (phase == K_DOWN && (((uint8_t)(sweeps - sweeps0) >= DOWN_SWEEPS && frames >= DOWN_MIN) || frames >= DOWN_MAX))
        phase = cur.held ? K_HELD : K_GAP, sweeps0 = sweeps, frames = 0;
    if (phase == K_HELD && (!cur.held || q_len))
        phase = K_GAP, sweeps0 = sweeps, frames = 0;
    if (phase == K_GAP && ((uint8_t)(sweeps - sweeps0) >= 1 || frames >= GAP_MAX)) phase = K_IDLE;
    if (phase == K_IDLE && q_len) {
        cur = queue[q_head];
        q_head = (q_head + 1) % QUEUE;
        q_len--;
        phase = K_DOWN, sweeps0 = sweeps, frames = 0;
    }
    return phase == K_DOWN || phase == K_HELD;
}

static void mods_in(uint8_t m) {
    if (m & M_SHIFT) ti_key(TMS_KEY_SHIFT);
    if (m & M_CTRL) ti_key(TMS_KEY_CONTROL);
    if (m & M_FCTN) ti_key(TMS_KEY_FUNCTION);
}

// a joystick's directions (GP_UP...) and fire, into the matrix: n 0 or 1
static void joystick(int n, uint32_t dirs, bool fire) {
    const int b = n ? TMS_KEY_JOY2_UP : TMS_KEY_JOY1_UP;
    if (dirs & GP_UP) ti_key(b + 0);
    if (dirs & GP_DOWN) ti_key(b + 1);
    if (dirs & GP_LEFT) ti_key(b + 2);
    if (dirs & GP_RIGHT) ti_key(b + 3);
    if (fire) ti_key(b + 4);
}

// a key with its modifiers, from a controller
static void press(combo_t c) {
    ti_key(c.key);
    mods_in(c.mods);
}

// A console controller: lines = the keypad's code as the kernel read it
static bool console(int n, uint8_t joy, uint8_t fire, uint8_t lines) {
    uint32_t dirs = 0;
    if (!(joy & 1)) dirs |= GP_UP;
    if (!(joy & 2)) dirs |= GP_RIGHT;
    if (!(joy & 4)) dirs |= GP_DOWN;
    if (!(joy & 8)) dirs |= GP_LEFT;
    const bool left = !(fire & 1), right = !(fire & 2);
    const int key = cvin_decode_key(lines & 0x0F);
    bool shot = left || right;
    if (key >= 0) {
        static const uint8_t digit[10] = {TMS_KEY_0, TMS_KEY_1, TMS_KEY_2, TMS_KEY_3, TMS_KEY_4,
                                          TMS_KEY_5, TMS_KEY_6, TMS_KEY_7, TMS_KEY_8, TMS_KEY_9};
        if (right) {
            // the right button turns the keypad to the answers and moves the
            // TI's programs ask for
            shot = left;
            if (key == 1) press(plain(TMS_KEY_Y));
            if (key == 2) press(plain(TMS_KEY_N));
            if (key == 0) press(with(TMS_KEY_EQUALS, M_FCTN));     // QUIT
            if (key == CVIN_HASH) press(with(TMS_KEY_8, M_FCTN));  // REDO
            if (key == CVIN_STAR) press(with(TMS_KEY_9, M_FCTN));  // BACK
        } else if (key <= 9) {
            press(plain(digit[key]));
        } else {
            press(plain(key == CVIN_HASH ? TMS_KEY_ENTER : TMS_KEY_SPACE));
        }
    }
    joystick(n, dirs, shot);
    return dirs || shot;
}

static bool pad(int n, const gamepad_t *p) {
    const uint32_t b = p->buttons, dirs = cvusb_pad_dirs(p);
    const bool shot = b & (GP_SOUTH | GP_EAST);
    joystick(n, dirs, shot);
    if (b & GP_WEST) press(plain(TMS_KEY_ENTER));
    if (b & GP_NORTH) press(plain(TMS_KEY_SPACE));
    if (b & GP_MINUS) press(plain(TMS_KEY_1));
    if (b & GP_PLUS) press(plain(TMS_KEY_2));
    if (b & GP_L) press(with(TMS_KEY_8, M_FCTN));
    if (b & GP_R) press(with(TMS_KEY_9, M_FCTN));
    if (b & GP_ZL) press(plain(TMS_KEY_Y));
    if (b & GP_ZR) press(plain(TMS_KEY_N));
    return dirs || shot;
}

void tikeys_frame(uint8_t joy1, uint8_t fire1, uint8_t lines1, uint8_t joy2, uint8_t fire2, uint8_t lines2,
                  const gamepad_t *pad1, const gamepad_t *pad2) {
    ti_keys_clear();
    // a typed key with the modifiers it was typed with; with none, the
    // modifiers held now (FCTN or SHIFT on their own, as some programs want)
    if (typing()) press(cur.c);
    else mods_in(pc_mods);
    bool sticks = console(0, joy1, fire1, lines1);
    sticks |= console(1, joy2, fire2, lines2);
    if (pad1) sticks |= pad(0, pad1);
    if (pad2) sticks |= pad(1, pad2);
    // ALPHA LOCK shares a line with the joysticks' up: on a real TI it has
    // to be up for them to work, so it reads as up while they're in use
    ti_alpha_lock(alpha && !sticks);
}
