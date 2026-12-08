#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Parrot Cart contributors
"""tosec2rpk.py -- TOSEC's TI-99/4A cartridges as .rpk files the plugin opens.

    python3 tools/tosec2rpk.py OUT_FOLDER ZIP_OR_FOLDER ...

TOSEC keeps a cartridge as a zip of its parts: NAME.c (the ROM at >6000),
NAME.d (its second bank), NAME.g (the GROMs from >6000), and sometimes
.bin files that don't say which they are. A big cartridge is two or three
zips, "(Part 1 of 2)" and so on. This puts each cartridge's parts in one
.rpk, the layout MAME uses, named as TOSEC names it without the part:

    Extended Basic v110 (1981)(Texas Instruments)[PHM 3026].rpk

The plugin opens .rpk, and finds a disk's cartridge by the PHM number in
its name. The plugin doesn't open .zip, which other plugins on the cart
open (and TOSEC's zips aren't one file per cartridge anyway).

A part flagged [a], [b], [h], [o] and so on is left out when the zip has
the part without a flag. Of two .g parts, the one without the GROMs'
header is the ROM (TOSEC's Demon Attack), and so is a lone 8K .g whose
program starts with CPU code (Typo II). The board: Mini Memory (PHM 3058) its own, MBX
cartridges theirs, a cartridge with a .d paged, the rest standard.
"""
import os
import re
import sys
import zipfile

FLAG = re.compile(r"\[(a\d*|b\d*|h\d*|o\d*|f\d*|t\d*|p\d*|cr[^\]]*|m[^\]]*)\]")
PART = re.compile(r"\s*\((Part|File) (\d+) of (\d+)\)")


def flagged(name):
    return bool(FLAG.search(name))


def group_name(zip_name):
    return PART.sub("", os.path.splitext(os.path.basename(zip_name))[0])


def cpu_code(b):
    """an 8K image whose first program starts with LWPI, LIMI or LI: a ROM
    for the CPU at >6000, not GROM (TOSEC's Typo II is called .g)"""
    if len(b) != 8192 or b[0] != 0xAA:
        return False
    def word(a):
        a -= 0x6000
        return b[a] << 8 | b[a + 1] if 0 <= a < len(b) - 1 else None
    p = word(0x6006)
    entry = word(p + 2) if p else None
    op = word(entry) if entry else None
    return op is not None and ((op & 0xFFE0) == 0x02E0 or op == 0x0300 or (op & 0xFFF0) == 0x0200)


def roles(members):
    """members: [(name, bytes)] -> {'grom': bytes, 'rom': bytes, 'rom2': bytes}"""
    out = {}
    by_ext = {}
    for name, data in members:
        ext = os.path.splitext(name)[1].lower()
        if ext == "":
            ext = ".bin"
        by_ext.setdefault(ext, []).append((name, data))
    # the part without a flag, if there's one
    def pick(lst):
        clean = [m for m in lst if not flagged(m[0])]
        return (clean or lst)[0][1]
    gs = [m for m in by_ext.get(".g", []) if not flagged(m[0])] or by_ext.get(".g", [])
    if gs:
        # two .g parts (Demon Attack): the GROMs have the header (>AA), and
        # the other, 8K, is the ROM
        headed = [m for m in gs if m[1][:1] == b"\xaa"]
        out["grom"] = (headed or gs)[0][1]
        for name, data in gs:
            if data is not out["grom"] and len(data) == 8192 and ".c" not in by_ext and "rom" not in out:
                out["rom"] = data
        if len(gs) == 1 and ".c" not in by_ext and cpu_code(out["grom"]):
            out["rom"] = out.pop("grom")
    if ".c" in by_ext:
        out["rom"] = pick(by_ext[".c"])
    if ".d" in by_ext:
        out["rom2"] = pick(by_ext[".d"])
    # .bin: bigger than 8K is GROM; of the 8K ones, one with a header (>AA)
    # when the others have none is GROM; the rest are the ROM's banks
    bins = [m for m in by_ext.get(".bin", []) if not flagged(m[0])] or by_ext.get(".bin", [])
    bins.sort(key=lambda m: int(PART.search(m[0]).group(2)) if PART.search(m[0]) else 0)
    rest = []
    for name, data in bins:
        if len(data) > 8192 and "grom" not in out:
            out["grom"] = data
        else:
            rest.append(data)
    headed = [d for d in rest if d[:1] == b"\xaa"]
    if "grom" not in out and len(rest) > 1 and len(headed) == 1:
        out["grom"] = headed[0]
        rest.remove(headed[0])
    for data in rest:
        if "rom" not in out:
            out["rom"] = data
        elif "rom2" not in out:
            out["rom2"] = data
    return out


def layout(pcb, files):
    res = "".join('      <rom id="%s" file="%s"/>\n' % (s, f) for s, f in files)
    sock = "".join('         <socket id="%s_socket" uses="%s"/>\n' % (s, s) for s, f in files)
    return ('<?xml version="1.0" encoding="utf-8"?>\n<romset version="1.0">\n   <resources>\n%s'
            '   </resources>\n   <configuration>\n      <pcb type="%s">\n%s      </pcb>\n'
            '   </configuration>\n</romset>\n' % (res, pcb, sock))


def main(argv):
    if len(argv) < 3:
        print(__doc__.strip().split("\n\n")[1], file=sys.stderr)
        return 2
    out_dir = argv[1]
    os.makedirs(out_dir, exist_ok=True)
    zips = []
    for p in argv[2:]:
        if os.path.isdir(p):
            zips += [os.path.join(p, f) for f in sorted(os.listdir(p)) if f.lower().endswith(".zip")]
        else:
            zips.append(p)
    groups = {}
    for z in zips:
        groups.setdefault(group_name(z), []).append(z)
    made = skipped = 0
    for name, parts in sorted(groups.items()):
        members = []
        try:
            for z in parts:
                with zipfile.ZipFile(z) as f:
                    for i in f.infolist():
                        if not i.is_dir():
                            members.append((i.filename, f.read(i)))
        except (zipfile.BadZipFile, OSError) as e:
            print("skipped %s: %s" % (name, e))
            skipped += 1
            continue
        r = roles(members)
        if "grom" not in r and "rom" not in r:
            print("skipped %s: no .c, .d, .g or .bin in it" % name)
            skipped += 1
            continue
        if "PHM 3058" in name:
            pcb = "minimem"
        elif "[MBX]" in name:
            pcb = "mbx"
        elif "rom2" in r:
            pcb = "paged"
        else:
            pcb = "standard"
        files = [(s, s + ".bin") for s in ("grom", "rom", "rom2") if s in r]
        path = os.path.join(out_dir, name + ".rpk")
        with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as f:
            f.writestr("layout.xml", layout(pcb, files))
            for s, fn in files:
                f.writestr(fn, r[s])
        made += 1
    print("%d cartridges made in %s, %d skipped" % (made, out_dir, skipped))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
