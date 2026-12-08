// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// tikeys.h -- what the player presses, as the TI-99/4A's keyboard and two
// joysticks.
//
//   a USB keyboard     the TI's keyboard. Letters, digits and the TI's own
//                      punctuation where a PC has them; Shift is SHIFT,
//                      Ctrl CTRL, Alt FCTN, Caps Lock ALPHA LOCK. The PC's
//                      other keys type what they show, with the FCTN or
//                      SHIFT the TI needs (' is FCTN O, - is SHIFT /),
//                      the arrows are FCTN E S D X, F1-F9 FCTN 1-9 (DEL,
//                      INS, ERASE, CLEAR, BEGIN, PROC'D, AID, REDO, BACK),
//                      F10 QUIT, Esc BACK, Backspace FCTN S, Delete DEL,
//                      Insert INS.
//   the console's controllers, 1 and 2: joysticks 1 and 2. Either fire
//                      button is the joystick's fire; the keypad's 0-9
//                      are the digits, # ENTER and * SPACE. With the right
//                      fire button held, the keypad gives 1 Y, 2 N, 0 QUIT,
//                      # REDO and * BACK instead (and no fire).
//   USB pads 1 and 2   joysticks 1 and 2: the d-pad or left stick, and the
//                      bottom and right face buttons fire. The left face
//                      button is ENTER, the top SPACE, - is 1 and + is 2
//                      (a cartridge's title screen picks with those), L is
//                      REDO, R BACK, ZL Y and ZR N.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "cvusb.h"

void tikeys_reset(void);
void tikeys_usb(const cvkey_t *k);          // each key from cvusb_key()
// Once a frame, before the machine runs it: the console's controllers as
// cvf_input() and cvf_input2() read them (low = pressed), and the pads
// (NULL: none). It sets the 9901's keyboard and joysticks.
void tikeys_frame(uint8_t joy1, uint8_t fire1, uint8_t lines1, uint8_t joy2, uint8_t fire2, uint8_t lines2,
                  const gamepad_t *pad1, const gamepad_t *pad2);
bool tikeys_alpha_lock(void);
// Type a character as if on the keyboard: A-Z, 0-9, space, '.', ',', '/',
// '-', '"', ':' and '\r' (ENTER). false if the queue is full.
bool tikeys_type(char c);
bool tikeys_busy(void);         // keys typed and not taken by the TI yet
