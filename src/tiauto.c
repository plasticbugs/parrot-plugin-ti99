// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// tiauto.c -- see tiauto.h.
#include "tiauto.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "ti99.h"
#include "tikeys.h"
#include "tms9901.h"
#include "strcase.h"

// ---- the name's tags -------------------------------------------------------------------
// A tag's text after its start word ("[req. PHM 3055 option 3]"): a copy
// of what follows, up to the ']', or NULL
static const char *tag(const char *name, const char *start, char *out, int max) {
    for (const char *p = strchr(name, '['); p; p = strchr(p + 1, '[')) {
        const size_t n = strlen(start);
        if (strncasecmp(p + 1, start, n) != 0) continue;
        const char *s = p + 1 + n;
        int k = 0;
        while (*s && *s != ']' && *s != ',' && k < max - 1) out[k++] = (char)toupper((unsigned char)*s++);
        out[k] = 0;
        return out;
    }
    return NULL;
}

void tiauto_parse(const char *name, tiauto_tags_t *t) {
    memset(t, 0, sizeof *t);
    char s[32];
    if (tag(name, "req. PHM ", s, sizeof s) || tag(name, "requires PHM ", s, sizeof s)) {
        t->phm = atoi(s);
        const char *o = strstr(s, "OPTION ");
        if (o) t->option = atoi(o + 7);
    }
    if (tag(name, "OLD DSK", s, sizeof s)) {
        memcpy(t->old, "DSK", 3);
        strncpy(t->old + 3, s, sizeof t->old - 4);
    } else if (tag(name, "DSK", s, sizeof s) && s[0] >= '1' && s[0] <= '3' && s[1] == '.') {
        memcpy(t->file, "DSK", 3);
        strncpy(t->file + 3, s, sizeof t->file - 4);
    }
}

// ---- the steps ---------------------------------------------------------------------------
// Each step waits for its text on the TI's screen (or, with none, for the
// TI to be reading its keyboard steadily), then types its keys.
#define STEPS 5
typedef struct {
    const char *wait;
    char keys[32];
} step_t;
static step_t steps[STEPS];
static int nsteps, at, waited, steady;
static uint8_t sweeps;
static bool typing;
static const char *next_key;

static void add(const char *wait, const char *keys) {
    if (nsteps == STEPS) return;
    steps[nsteps].wait = wait;
    strncpy(steps[nsteps].keys, keys, sizeof steps[0].keys - 1);
    nsteps++;
}

void tiauto_start(const tiauto_tags_t *t, bool cart) {
    nsteps = at = waited = steady = 0;
    typing = false;
    sweeps = tms9901.KeySweeps;
    char line[40];
    if (cart) {
        add("ANY KEY", " ");                        // the title screen
        add("FOR TI BASIC", "2");                   // the cartridge's first program on the TI's menu
        if (t->phm == 3055 && t->file[0]) {         // Editor/Assembler: option 3 (LOAD AND RUN) or 5 (RUN PROGRAM FILE)
            const int o = t->option == 5 ? 5 : 3;
            line[0] = (char)('0' + o);
            line[1] = 0;
            add(o == 5 ? "RUN PROGRAM FILE" : "LOAD AND RUN", line);
            strcpy(line, t->file);
            strcat(line, "\r");
            add("FILE NAME", line);
        } else if (t->phm == 3042 && t->file[0]) {  // Tunnels of Doom: its quest, from DSK1
            add("LOAD DATA FROM", "2");
            strcpy(line, t->file);
            strcat(line, "\r");
            add("FILENAME", line);
        } else if (t->phm == 3041 && t->file[0]) {  // Adventure: its own title, then where the adventure is
            add("ANY KEY TO BEGIN", " ");
            strcpy(line, t->file);
            strcat(line, "\r");
            add("WHERE IS THE DATA BASE", line);
        }
    } else if (t->old[0]) {                          // TI BASIC: OLD DSK1.NAME, then RUN
        add("ANY KEY", " ");
        add("FOR TI BASIC", "1");
        strcpy(line, "OLD ");
        strcat(line, t->old);
        strcat(line, "\r");
        add("TI BASIC READY", line);
        add(NULL, "RUN\r");
    }
}

void tiauto_cancel(void) { nsteps = at = 0; }
bool tiauto_active(void) { return at < nsteps; }

// the text on the TI's screen, in either case, as the TI's own characters
// (codes as in ASCII) or as TI BASIC's (96 on)
static bool on_screen(const char *text) {
    const uint8_t *v = ti_vdp.vram + ((ti_vdp.reg[2] & 0x0F) << 10);
    const int n = (int)strlen(text), cells = ti_vdp.reg[1] & 0x10 ? 960 : 768;
    for (int off = 0; off <= 0x60; off += 0x60)
        for (int i = 0; i + n <= cells; i++) {
            int k = 0;
            for (; k < n; k++) {
                int c = (uint8_t)(v[i + k] - off);
                if (c >= 'a' && c <= 'z') c -= 32;
                if (c != text[k]) break;
            }
            if (k == n) return true;
        }
    return false;
}

void tiauto_frame(void) {
    if (at >= nsteps) return;
    // the TI reading its keyboard on each of the last 30 frames
    const uint8_t s = tms9901.KeySweeps;
    steady = s != sweeps ? steady + 1 : 0;
    sweeps = s;
    if (typing) {
        while (*next_key && tikeys_type(*next_key)) next_key++;
        if (!*next_key && !tikeys_busy()) typing = false, at++, waited = 0;
        return;
    }
    const step_t *st = &steps[at];
    if (++waited > 60 * 40) {                       // 40 seconds and it never came: stop
        nsteps = 0;
        return;
    }
    if (st->wait ? on_screen(st->wait) && steady >= 2 : steady >= 30) {
        typing = true;
        next_key = st->keys;
    }
}
