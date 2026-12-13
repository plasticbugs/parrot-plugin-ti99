// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// TI-99/4A: a Texas Instruments TI-99/4A on the ColecoVision. The TI's
// TMS9900 runs on the cart (DS994a's core, vendor/ds994a); its video and
// sound chips are the ColecoVision's own, so its picture and sound are
// copied to the console's chips a frame at a time (src/ti99.c).
//
// It starts with the console's ROM and GROMs from /BIOS/ti99_4a.zip (the
// menu asks for it if it isn't there), TI's disk controller if its ROM is
// on the card too (/BIOS/ti-disk.ctg), and what the menu opened:
//
//   a cartridge (.rpk, .ctg, a .bin set): that, with Name_1.dsk to
//     Name_3.dsk beside it in DSK1-DSK3
//   a disk (.dsk): in DSK1, with the rest of its set in DSK2 and DSK3
//     (Name_2.dsk, or TOSEC's "(Disk 2 of 3)"), and the cartridge it needs
//     (TOSEC's "[req. PHM 3026]", or Name.rpk for Name_1.dsk), with the keys
//     to get it going typed for the player (src/tiauto.c)
//   nothing: the TI's title screen, and TI BASIC
//
// The disk menu (src/timenu.c) changes disks while the TI waits.
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "strcase.h"

#include "pico/stdlib.h"

#include "cvdiag.h"
#include "cvframes.h"
#include "cvinput.h"
#include "cvpsram.h"
#include "cvsd.h"
#include "cvusb.h"
#include "gbkernel.h"
#include "handoff.h"
#include "ti99.h"
#include "tiauto.h"
#include "tidisk.h"
#include "tifdc.h"
#include "tikeys.h"
#include "tiload.h"
#include "timenu.h"

fs_t ti_fs;
static ti_cart_t cart;
static char name[16] = "BASIC";        // the cartridge's, for the note
static uint8_t list[CVF_LIST_MAX];

static void alive(void) { cvf_task(time_us_32()); }

// ---- the PSRAM ---------------------------------------------------------------------------
//   0x000000  2 MB   a file as it is on the card
//   0x200000  4 MB   a big cartridge's ROM
//   0x600000  32K    a Super Space cartridge's RAM
//   0x608000  72K    room to unpack a .ctg
//   0x620000  8K     TI's disk DSR
//   0x630000  1080K  the three drives' disks, 360K each
//   0x740000  8.4K   the card sectors they're in
//   0x744000  17K    the TI's video chip, while the disk menu is up
//   0x74C000  1K     the menu's order of its files
//   0x750000  40K    the menu's files
//   0x75A000  640    folders, while a disk's cartridge is looked for
#define PS(off) (CVPSRAM_CACHED + (off))
static const tiload_mem_t mem = {
    // 2 MB for a file as it is on the card, 4 MB for a big cartridge's
    // ROM, 32K for a Super Space cart's RAM, 72K to unpack a .ctg in
    PS(0), 0x200000, PS(0x200000), 0x400000, PS(0x600000), PS(0x608000), alive};
#define DSR_ROM PS(0x620000)            // TI's disk DSR, 8K

// ---- names -------------------------------------------------------------------------------
static bool ends_with(const char *s, const char *end) {
    const size_t n = strlen(s), e = strlen(end);
    return n >= e && strcasecmp(s + n - e, end) == 0;
}

// path's folder into dir ("/TI99"; "/" for the top)
static void dir_of(const char *path, char *dir, size_t max) {
    tidisk_copy(dir, max, path);
    char *slash = strrchr(dir, '/');
    if (slash) *(slash == dir ? slash + 1 : slash) = 0;
}

// The cart's name from its file: the last part, without the extension and,
// for a .bin set, the part's letter.
static void name_from(const char *path) {
    const char *s = strrchr(path, '/');
    s = s ? s + 1 : path;
    size_t n = strlen(s);
    const char *dot = strrchr(s, '.');
    if (dot) {
        const bool bin = strcasecmp(dot, ".bin") == 0;
        n = (size_t)(dot - s);
        if (bin && n > 1) n--;
    }
    if (n > sizeof name - 1) n = sizeof name - 1;
    for (size_t i = 0; i < n; i++) name[i] = s[i] >= 'a' && s[i] <= 'z' ? (char)(s[i] - 32) : s[i];
    name[n] = 0;
}

// ---- the start -------------------------------------------------------------------------
enum { RUN, STOP, WAIT };       // the TI runs; a message until RESET; a message until a key
static int state = RUN;
static int disk_rom;            // tiload_disk_rom()'s answer
static const char *msg[10];
static int nmsg;
static const char *note_text;   // the menu's note for the message (NULL: its first line)
static char err[40], line2[40], line3[40];

static void say(int st, const char *a, const char *b, const char *c, const char *d) {
    state = st;
    nmsg = 0;
    const char *in[] = {a, b, c, d};
    for (int i = 0; i < 4; i++)
        if (in[i]) msg[nmsg++] = in[i], msg[nmsg++] = "";
    msg[nmsg++] = st == WAIT ? "FIRE OR A KEY: GO ON" : "RESET: BACK TO THE MENU";
}

static void no_disk_rom(int st) {
    say(st, disk_rom < 0 ? "THE DISK ROM ISN'T TI'S" : "DISKS NEED TI'S DISK ROM:", "PUT TI-DISK.CTG IN /BIOS",
        "(OR MAME'S TI99_FDC.ZIP)", NULL);
    note_text = "TI99: NEED /BIOS/TI-DISK.CTG";
}

static bool load_cart(const char *path, const fs_file_t *f) {
    name_from(path);
    return tiload_cart(&ti_fs, path, f, &mem, &cart, err);
}

static void mount(int d, const fs_file_t *f, const char *dir) {
    char e[40];
    if (!tidisk_mount(d, f, dir, e)) {
        snprintf(line3, sizeof line3, "DSK%c: %.30s", '1' + d, e);
        say(WAIT, line3, NULL, NULL, NULL);
    }
}

// The disks of the set the opened one is in, into DSK2 and DSK3: for
// Name_1.dsk, Name_2.dsk and Name_3.dsk; for TOSEC's "Name (Disk 1 of 3)
// [...]", the others whose names start "Name (Disk 2 of 3)" and so on.
static void mount_set(const char *dir, const char *opened) {
    const char *dk = strstr(opened, "(Disk ");
    const size_t pre = dk ? (size_t)(dk - opened) : 0;
    const size_t n = strlen(opened);
    const bool pico = n > 6 && opened[n - 6] == '_' && opened[n - 5] >= '1' && opened[n - 5] <= '3' && !dk;
    if (!dk && !pico) return;
    fs_file_t found[4];
    memset(found, 0, sizeof found);
    fs_dir_t *d = &ti_fs.dir;
    if (fs_dir_open_path(&ti_fs, d, dir) != FS_OK) return;
    fs_file_t e;
    while (fs_dir_next(&ti_fs, d, &e) > 0) {
        const char *l = d->lname;
        if (e.is_dir || l[0] == '.' || !ends_with(l, ".dsk") || strcmp(l, opened) == 0) continue;
        int k = 0;
        if (pico && strlen(l) == n && strncasecmp(l, opened, n - 5) == 0) k = l[n - 5] - '0';
        if (dk && strncmp(l, opened, pre) == 0 && strncmp(l + pre, "(Disk ", 6) == 0) k = atoi(l + pre + 6);
        if (k >= 1 && k <= 3 && !found[k].first_clus) found[k] = e;
    }
    int next = 1;
    for (int k = 1; k <= 3 && next < TIFDC_DRIVES; k++)
        if (found[k].first_clus) mount(next++, &found[k], dir);
}

static const struct { uint16_t phm; const char *name; } carts[] = {
    {3026, "EXTENDED BASIC"}, {3055, "EDITOR/ASSEMBLER"}, {3041, "ADVENTURE"}, {3042, "TUNNELS OF DOOM"},
    {3058, "MINI MEMORY"}, {3035, "TERMINAL EMULATOR II"}, {3113, "MULTIPLAN"}, {3040, "TI LOGO"},
    {3020, "MUSIC MAKER"}, {3011, "SPEECH EDITOR"},
};

// A .dsk the menu opened: in DSK1, its set beside it, the cartridge it
// needs, and the keys for it
static bool start_disk(const cvl_t *b, const char *dir, const char *file) {
    if (disk_rom != 1) {
        no_disk_rom(STOP);
        return false;
    }
    fs_file_t f, look;
    cvsd_launched_file(b, &f);
    if (fs_find(&ti_fs, b->path, &look) == FS_OK && look.first_clus == f.first_clus) f.attr = look.attr;
    if (!tidisk_mount(0, &f, dir, err)) {
        say(STOP, "DSK1:", err, NULL, NULL);
        return false;
    }
    mount_set(dir, file);
    // the cartridge: Name.rpk for Name_1.dsk, else the one TOSEC names; or
    // for a disk with a LOAD program, Extended BASIC, which runs it
    tiauto_tags_t tags;
    tiauto_parse(file, &tags);
    char stem[64] = "", path[260];
    const size_t n = strlen(file);
    if (n > 6 && file[n - 6] == '_' && file[n - 5] >= '1' && file[n - 5] <= '3') snprintf(stem, sizeof stem, "%.*s", (int)(n - 6), file);
    fs_file_t cf;
    bool have = tidisk_find_cart(dir, tags.phm, stem, path, &cf);
    if (tags.phm == 3042 && !tags.file[0]) {
        // Tunnels of Doom: the quest QUEST, if it's there, or the disk's first file
        char q[11];
        if (tidisk_has_file(0, "QUEST")) strcpy(tags.file, "QUEST");
        else if (tidisk_file(0, 0, q)) strcpy(tags.file, q);
    }
    if (!have && !tags.phm && !stem[0] && !tags.old[0] && tidisk_has_file(0, "LOAD")) {
        tags.phm = 3026;
        have = tidisk_find_cart(dir, 3026, NULL, path, &cf);
        if (!have) tags.phm = 0;
    }
    alive();
    if (have) {
        if (!load_cart(path, &cf)) {
            say(STOP, name, err, NULL, NULL);
            return false;
        }
    } else if (tags.phm) {
        const char *cn = "";
        for (unsigned i = 0; i < sizeof carts / sizeof carts[0]; i++)
            if (carts[i].phm == tags.phm) cn = carts[i].name;
        snprintf(line2, sizeof line2, "PHM %d %s", tags.phm, cn);
        say(WAIT, "THIS DISK NEEDS A CARTRIDGE:", line2, "PUT IT IN /TI99 (TOSEC2RPK.PY)", NULL);
        tags.phm = 0;
        tags.file[0] = 0;
    }
    tiauto_start(&tags, have);
    return true;
}

// A cartridge's own disks beside it: Name_1.dsk to Name_3.dsk
static void cart_disks(const char *path, const char *dir) {
    if (disk_rom != 1) return;
    const char *s = strrchr(path, '/');
    s = s ? s + 1 : path;
    char stem[80];
    tidisk_copy(stem, sizeof stem, s);
    char *dot = strrchr(stem, '.');
    if (!dot) return;
    if (strcasecmp(dot, ".bin") == 0 && dot - stem > 1) dot--;     // a .bin set's letter
    *dot = 0;
    for (int d = 0; d < TIFDC_DRIVES; d++) {
        char p[260];
        fs_file_t f;
        snprintf(p, sizeof p, "%s/%s_%d.dsk", strcmp(dir, "/") == 0 ? "" : dir, stem, d + 1);
        if (fs_find(&ti_fs, p, &f) == FS_OK && !f.is_dir) mount(d, &f, dir);
    }
}

static bool start(void) {
    if (!cvpsram_init()) {
        say(STOP, "NO PSRAM", NULL, NULL, NULL);
        return false;
    }
    if (!cvsd_card_in() || (!cvsd_resume() && !cvsd_init()) || fs_mount(&ti_fs, cvsd_read) != FS_OK) {
        say(STOP, "THE CARD DIDN'T START", NULL, NULL, NULL);
        return false;
    }
    alive();
    fs_file_t need;
    const char *need_path = cvsd_need(0, &need);
    bool need_bad = false;
    if (!tiload_bios(&ti_fs, need_path, need_path ? &need : NULL, &mem, &need_bad, err)) {
        if (need_bad) cvsd_need_bad(0);
        say(STOP, err, NULL, NULL, NULL);
        return false;
    }
    alive();
    disk_rom = tiload_disk_rom(&ti_fs, &mem, DSR_ROM);
    if (disk_rom == 1) tifdc_set_rom(DSR_ROM);
    static const tidisk_mem_t dmem = {PS(0x630000), (uint32_t *)PS(0x740000), (fs_file_t *)PS(0x75A000)};
    tidisk_init(&ti_fs, &dmem, alive);
    alive();
    const cvl_t *b = cvf_launch();
    char dir[96] = "/TI99";
    if (b && b->path[0]) {
        dir_of(b->path, dir, sizeof dir);
        const char *file = strrchr(b->path, '/') ? strrchr(b->path, '/') + 1 : b->path;
        if (ends_with(b->path, ".dsk")) {
            if (!start_disk(b, dir, file)) return false;
        } else {
            fs_file_t f;
            cvsd_launched_file(b, &f);
            if (!load_cart(b->path, &f)) {
                say(STOP, err, NULL, NULL, NULL);
                return false;
            }
            cart_disks(b->path, dir);
        }
    }
    static const timenu_mem_t mm = {PS(0x744000), (fs_file_t *)PS(0x750000), (uint16_t *)PS(0x74C000)};
    timenu_init(&mm, dir);
    return true;
}

// ---- the note: the menu's bottom line after RESET ----------------------------------------
static uint32_t ti_frames, busy_us, note_at, note_frames, note_tv;

static void note(void) {
    const uint32_t now = time_us_32();
    if (now - note_at < 1000000) return;
    const uint32_t tv = cvf_frames() - note_tv, frames = ti_frames - note_frames;
    static char s[80];
    // TI frames against the TV's in the last second, and the CPU's time for one
    const uint32_t per = frames ? busy_us / frames : 0;
    snprintf(s, sizeof s, "TI99 %.10s %lu/%lu %lu.%lums", name, (unsigned long)frames, (unsigned long)tv,
             (unsigned long)(per / 1000), (unsigned long)(per % 1000 / 100));
    s[32] = 0;                  // the note's most
    cvf_note(s);
    note_at = now;
    note_frames = ti_frames;
    note_tv = cvf_frames();
    busy_us = 0;
}

// on the way back to the menu: what the TI wrote to its disks
static void leave(void) {
    while (tidisk_flush()) {}
}

int main(void) {
    static const cvf_config_t cfg = {gbkernel_bin, GBKERNEL_BIN_LEN, handoff_bin, HANDOFF_BIN_LEN};
    cvf_start(&cfg);
    cvd_start();
    cvf_note("TI99 starting");
    ti_power_on();
    tikeys_reset();

    const bool ok = start();
    if (ok) {
        ti_set_cart(&cart);
        ti_start();
        cvf_on_exit(leave);
    }
    if (state != RUN) {
        tiscr_message(msg, nmsg);
        static char s[33];
        snprintf(s, sizeof s, "TI99: %.26s", msg[0]);
        cvf_note(note_text ? note_text : s);
    } else {
        cvf_note("TI99 running");
    }
    cvusb_start();              // after the kernel's start: a host, for the hub's keyboard and pads

    bool pending = false;       // a list made and not taken yet
    bool flushed = false;       // a card sector written back this frame
    uint32_t seen = cvf_frames();
    size_t len = 0;
    uint8_t last_key = 0x0F, last_fire = 0;    // (fire held at the start: not a press)
    uint32_t last_pad = 0;
    note_at = time_us_32();
    note_tv = seen;
    for (;;) {
        const uint32_t t = time_us_32();
        cvf_task(t);            // RESET, the console off, the menu combination: back to the menu
        cvusb_task();
        cvkey_t k;
        while (cvusb_key(&k)) {
            if (timenu_is_open()) timenu_key(&k);
            else if (k.down && k.usage == 0x45 && state == RUN) timenu_open();     // F12
            else if (state == WAIT && k.down) state = RUN;
            else {
                if (k.down) tiauto_cancel();
                tikeys_usb(&k);
            }
        }
        // never drop a list: the mirror already counts on it
        if (pending && cvf_publish(list, len)) pending = false;
        if (pending || cvf_frames() == seen) {
            // between frames: a sector the TI wrote, back to the card
            if (!flushed && state == RUN) flushed = true, tidisk_flush();
            continue;
        }
        seen = cvf_frames();
        flushed = false;
        if (ok) {
            uint8_t j1, f1, k1, j2, f2, k2;
            cvf_input(&j1, &f1, &k1);
            cvf_input2(&j2, &f2, &k2);
            gamepad_t p1, p2;
            const bool has1 = cvusb_pad(0, &p1), has2 = cvusb_pad(1, &p2);
            const uint32_t pb = (has1 ? p1.buttons : 0) | (has2 ? p2.buttons : 0);
            const int key = cvin_decode_key(k1 & 0x0F);
            const bool new_key = key >= 0 && (k1 & 0x0F) != last_key, new_pad = (pb & ~last_pad) != 0;
            const bool menu_combo = (new_key && key == 5 && !(f1 & 2)) || (pb & ~last_pad & (GP_HOME | GP_CAPTURE));
            const bool new_fire = (~f1 & last_fire & 3) != 0;
            last_key = k1 & 0x0F;
            last_pad = pb;
            last_fire = f1;
            if (state == WAIT && (new_key || new_pad || new_fire)) state = RUN;
            const bool was_open = timenu_is_open();
            timenu_frame(j1, f1, k1, has1 ? &p1 : NULL);    // (closed, it notes what's held)
            if (state == RUN && !was_open && menu_combo) timenu_open();
            if (state == RUN && !was_open && !timenu_is_open()) {
                if (new_key || new_pad) tiauto_cancel();
                tiauto_frame();
                tikeys_frame(j1, f1, k1, j2, f2, k2, has1 ? &p1 : NULL, has2 ? &p2 : NULL);
                const uint32_t t0 = time_us_32();
                ti_frame();
                busy_us += time_us_32() - t0;
                ti_frames++;
                note();
            }
        }
        len = ti_list(list);
        pending = true;
    }
}
