// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// tiauto.h -- getting a disk going: what a disk's file name says it needs
// (TOSEC's tags), and the keys typed for it once the TI is ready for them.
//
//   [req. PHM 3026]          the cartridge it needs (Extended BASIC here)
//   [req. PHM 3055 option 3] Editor/Assembler, and the option on its menu
//   [DSK1.ADVENTURE]         the file to load (Editor/Assembler, Adventure)
//   [OLD DSK1.CHECKBOOK]     a TI BASIC program: OLD it, then RUN
//
// With a cartridge: any key on the title screen, then 2 for the
// cartridge (Extended BASIC then runs DSK1.LOAD by itself), then the
// option and the file, if the name gives them. Each step waits for its
// prompt on the TI's screen and for the TI to read its keyboard, as a
// person would; a key the player presses ends it.
#pragma once
#include <stdbool.h>

typedef struct {
    int phm;            // the cartridge's PHM number, 0 for none
    int option;         // Editor/Assembler's option, 0 for none
    char file[24];      // "DSK1.ADVENTURE", or "" (Tunnels of Doom: "QUEST")
    char old[24];       // "DSK1.CHECKBOOK", or ""
} tiauto_tags_t;

void tiauto_parse(const char *name, tiauto_tags_t *t);
void tiauto_start(const tiauto_tags_t *t, bool cart);
void tiauto_frame(void);        // once a TI frame, before tikeys_frame()
void tiauto_cancel(void);
bool tiauto_active(void);
