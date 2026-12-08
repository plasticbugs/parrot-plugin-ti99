#!/bin/sh
# test/run.sh -- everything about the kit that a Mac can check.
#
#   test/run.sh [example ...]      default: the template's plugin and every example
#
# For each plugin:
#   1. its own main.c is built for the Mac and run against models of the
#      console, the card, the pads and the PSRAM (test/host/host.c), with a
#      script of inputs; what it showed, played, sent and wrote is checked
#   2. the lists it sent the console are played to the SDK's real Z80
#      kernel in headless MAME (tools/mame-replay.sh), and MAME's picture
#      must be the model's, pixel for pixel
# and for the card examples, on FAT16, FAT32 and exFAT images made by
# tools/mkcard.sh (hdiutil on a Mac), macOS's own fsck and a mount afterwards.
# On Linux, with dosfstools and mtools, the FAT16 and FAT32 cards in an MBR
# (the ones tools/new-plugin.py's tests make) work too: fsck.fat checks
# them and mtools reads the save. exFAT and GPT images need a Mac, and are
# skipped elsewhere. NO_HDIUTIL=1 takes the Linux way on a Mac.
#
# Output in $TMPDIR/parrotcart-test (pictures: */screen.png).
# NO_MAME=1 skips step 2. Step 2 needs mame, sjasmplus and the ColecoVision
# BIOS, coleco.zip (MAME's name for it), which the kit doesn't have. Put
# coleco.zip in a folder of your own and name that folder in MAME_ROMPATH:
#   MAME_ROMPATH=$HOME/mame/roms test/run.sh
# or put it where MAME already looks: the rompath in its mame.ini, or with
# no mame.ini, a roms folder in the folder you run this from. Without it,
# step 2 is skipped and the script says why.
# What this can't check is the cart itself: USB, the real card, the PSRAM
# chip, timing on the bus. docs/testing.md has the console test plan.
set -e
kit=$(cd "$(dirname "$0")/.." && pwd)
out=${TMPDIR:-/tmp}/parrotcart-test
mkdir -p "$out"
# a name that isn't a test here would run nothing and pass: say so instead
names=$(sed -n 's/^if wanted \([A-Za-z0-9_-]*\);.*/\1/p' "$0" | sort -u)
for want in "$@"; do
    printf '%s\n' "$names" | grep -qx -- "$want" || {
        echo "test/run.sh: no test called \"$want\". The tests:" $names >&2
        exit 2
    }
done
nl='
'
status=0
have_mame=1
[ -n "$NO_MAME" ] && have_mame=0
command -v mame >/dev/null 2>&1 && command -v sjasmplus >/dev/null 2>&1 || have_mame=0
[ $have_mame = 1 ] || echo "(no MAME step: NO_MAME is set, or mame or sjasmplus isn't installed)"
# is the BIOS where MAME looks? (asked headless, as tools/mame-replay.sh runs MAME)
. "$kit/tools/mame/bios.sh"
if [ $have_mame = 1 ] && ! bios_check; then
    have_mame=0
    echo "(no MAME step, so the lists aren't played to the real kernel:"
    printf '%s\n' "$bios_why" | sed 's/^/  /'
    echo "  docs/testing.md has more.)"
fi

# run NAME DIR [build options] [patterns] -- with PC_* in the environment;
# then the log must match each pattern (grep -E), and must not match a
# pattern that starts with ! ('!psg.* F0': no such line). The build options come
# first, as test/host/build.sh and sim/run.sh take them, for a plugin with
# sources outside DIR: --src PATTERN, --vendor PATTERN (someone else's
# code: no UBSan, no warnings), --include DIR, --define NAME[=V]. (sh keeps
# a function's PC_*=... after it returns: they are cleared, so one run's
# script isn't the next's.)
# A frame plugin whose lists run back to back says so in its CMakeLists.txt
# (parrotcart_frames(TARGET BACK_TO_BACK)), or PC_BACK_TO_BACK=1 here: the
# model and the MAME step then check that the console goes straight from
# one list into the next, instead of failing lists longer than a frame.
run() {
    run_one "$@"
    unset PC_SCRIPT PC_END PC_CARD PC_OPEN PC_ID PC_NO_PSRAM PC_NO_LAUNCH PC_BACK_TO_BACK PC_B2B_T PC_B2B_PSG PC_NEED0 PC_NEED1 PC_NEED2 PC_NEED3
}
run_one() {
    name=$1; dir=$2; shift 2
    o=$out/$name
    rm -rf "$o"; mkdir -p "$o"
    printf '%s\n' "$name"
    # the build's options, a line each (so a value keeps its spaces), and no globbing until build.sh
    bopts=
    while [ $# -gt 1 ]; do
        case "$1" in --src|--vendor|--include|--define) bopts="$bopts$1$nl$2$nl"; shift 2 ;; *) break ;; esac
    done
    [ -d "$dir" ] || { echo "  (not here: $dir)"; return 0; }
    set -f; IFS=$nl
    # shellcheck disable=SC2086
    if ! "$kit/test/host/build.sh" "$dir" "$o/run" $bopts 2>"$o/build.log"; then built=0; else built=1; fi
    set +f; IFS=' 	'"$nl"
    if [ $built = 0 ]; then
        echo "  the Mac build FAILED:"; sed 's/^/    /' "$o/build.log" | head -20; status=1
        unset PC_SCRIPT PC_OPEN PC_CARD PC_NO_PSRAM PC_END PC_BACK_TO_BACK PC_B2B_T PC_B2B_PSG PC_NEED0 PC_NEED1 PC_NEED2 PC_NEED3; return 0
    fi
    if grep -v '^ld: warning' "$o/build.log" | grep -q 'warning:'; then echo "  FAIL: warnings:"; grep 'warning:' "$o/build.log" | sed 's/^/    /' | head; status=1; fi
    PC_OUT=$o "$o/run" || status=1
    # (sh keeps a function's VAR=value prefixes set after it: not into the next run)
    unset PC_SCRIPT PC_OPEN PC_CARD PC_NO_PSRAM PC_END PC_BACK_TO_BACK PC_B2B_T PC_B2B_PSG PC_NEED0 PC_NEED1 PC_NEED2 PC_NEED3
    log_check "$o/log.txt" "$@" || status=1
    python3 -I "$kit/tools/png256.py" check "$o/screen.png" >/dev/null || { echo "  FAIL: screen.png isn't a 256x192 screenshot"; status=1; }
    if [ $have_mame = 1 ]; then
        if "$kit/tools/mame-replay.sh" "$o/lists.bin" "$o" 120 >"$o/mame.log" 2>&1 &&
           python3 -I "$kit/tools/png256.py" same "$o/screen.png" "$o/mame-256x192.png" >>"$o/mame.log" 2>&1; then
            echo "  MAME: the real kernel shows the same picture ($(grep -o '[0-9]* of [0-9]* lists run' "$o/mame.log"))"
            if grep -q 'longer than their TV frame' "$o/mame.log" && ! grep -q 'replay: 0 lists took longer' "$o/mame.log"; then
                echo "  FAIL in MAME: $(grep 'longer than' "$o/mame.log")"; status=1
            fi
            if grep -q 'lists back to back' "$o/mame.log"; then
                if grep -q ' 0 of them followed by a wait' "$o/mame.log"; then
                    echo "  MAME: $(grep -o '[0-9]* lists back to back' "$o/mame.log"), none followed by a wait"
                else echo "  FAIL in MAME: $(grep 'back to back' "$o/mame.log" | sed 's/^replay: //')"; status=1; fi
            fi
        else
            echo "  FAIL in MAME:"; tail -3 "$o/mame.log" | sed 's/^/    /'; status=1
        fi
    fi
}

# log_check LOG PATTERN... -- LOG must match each pattern (grep -E), and
# not one that starts with !; 1 if it doesn't, saying why
log_check() (
    log=$1; shift
    ok=0
    for want in "$@"; do
        case $want in
        !*) ! grep -Eq -- "${want#!}" "$log" ||
                { echo "  FAIL: $log has: ${want#!}"; grep -E -- "${want#!}" "$log" | head -3 | sed 's/^/    /'; ok=1; } ;;
        *) grep -Eq -- "$want" "$log" || { echo "  FAIL: nothing in $log matches: $want"; ok=1; } ;;
        esac
    done
    exit $ok
)

wanted() { [ -z "$ONLY" ] && return 0; case " $ONLY " in *" $1 "*) return 0 ;; esac; return 1; }
ONLY="$*"

# The card helpers leave the caller's variables alone: each runs in a
# subshell, ( ... ), so the names it uses are its own, and a check that
# fails sets status=1 through its exit code.

# a card image: FILESYSTEM:LAYOUT:NAME -> $out/card-NAME.cdr, from a small
# tree, with more folders and files if asked:
#   card SPEC [/FOLDER ...] [FILE=/PATH ...]
# a FILE=/PATH copies FILE (on this computer) to /PATH on the card, making
# its folders: card "MS-DOS FAT32:MBRSPUD:game" "$out/game.rom=/GAMES/Game one.rom".
# FILESYSTEM and LAYOUT are hdiutil's names; tools/mkcard.sh makes it (a
# plugin's own cards too: it gives the volume a name, which hdiutil needs
# when the folder's name is longer than 11 characters)
card() (
    fsname=${1%%:*}; rest=${1#*:}; layout=${rest%%:*}; cname=${rest#*:}
    shift
    tree=$out/tree
    rm -rf "$tree" "$out/card-$cname.cdr"
    mkdir -p "$tree/NOTES" "$tree/PLUGINS"
    for d in "$@"; do
        case $d in
        *=/*) src=${d%%=/*}; dst=/${d#*=/}     # (first: FILE is often a full path)
            [ -f "$src" ] || { echo "  FAIL: card: no file $src"; exit 1; }
            mkdir -p "$tree$(dirname "$dst")"; cp "$src" "$tree$dst" ;;
        /*) mkdir -p "$tree$d" ;;
        *) echo "  FAIL: card: $d is neither /FOLDER nor FILE=/PATH"; exit 1 ;;
        esac
    done
    printf 'Hello from the card.\nThis is the first file.\n' > "$tree/A first file.txt"
    i=1; : > "$tree/NOTES/Long story.txt"
    while [ $i -le 60 ]; do echo "Line $i of a story long enough to scroll, and to wrap around the screen's 30 columns." >> "$tree/NOTES/Long story.txt"; i=$((i + 1)); done
    case $fsname in "MS-DOS FAT16") fs=fat16 ;; "MS-DOS FAT32") fs=fat32 ;; *) fs=exfat ;; esac
    case $layout in GPT*) lay=gpt ;; *) lay=mbr ;; esac
    "$kit/tools/mkcard.sh" "$tree" "$out/card-$cname.cdr" $fs $lay
)

# hdiutil detach, again with -force if the disk is busy (Spotlight, or
# another test's attach at the same moment)
detach() { hdiutil detach -quiet "$1" 2>/dev/null || { sleep 1; hdiutil detach -quiet -force "$1"; }; }

# without hdiutil (Linux): the first partition's byte offset in an MBR image
part_offset() { python3 -I -c 'import struct,sys; d=open(sys.argv[1],"rb").read(512); print(struct.unpack_from("<I", d, 454)[0] * 512 if d[510:512] == b"\x55\xaa" else 0)' "$1"; }
# (NO_HDIUTIL=1: the Linux way on a Mac too, with Homebrew's dosfstools
# and mtools)
have_hdiutil=0
[ -n "${NO_HDIUTIL:-}" ] || ! command -v hdiutil >/dev/null 2>&1 || have_hdiutil=1
# a card spec only a Mac can make (exFAT, or GPT): say so, and skip it
mac_only() {
    [ $have_hdiutil = 0 ] || return 1
    case $1 in ExFAT:*|*:GPT*) echo "  (skipped on this computer: $1 needs a Mac's hdiutil)"; return 0 ;; esac
    return 1
}

# macOS's opinion of an image the plugin wrote to: fsck (card_fsck NAME FS,
# FS as hdiutil names it: "MS-DOS FAT32", ExFAT)
card_fsck() { fsck_card "$@" || status=1; }
fsck_card() (
    cname=$1; fs=$2
    img=$out/card-$cname.cdr
    if [ $have_hdiutil = 0 ]; then
        # (Linux: fsck.fat on a copy of the partition, as it takes no offset)
        case $fs in ExFAT) echo "  FAIL: an exFAT card needs a Mac's hdiutil"; exit 1 ;; esac
        command -v fsck.fat >/dev/null 2>&1 || { echo "  FAIL: no fsck.fat: install dosfstools (and mtools)"; exit 1; }
        off=$(part_offset "$img")
        dd if="$img" of="$out/fsck-$cname.part" bs=512 skip=$((off / 512)) 2>/dev/null
        fsck_ok=1
        fsck.fat -n "$out/fsck-$cname.part" >"$out/fsck-$cname.log" 2>&1 || { echo "  FAIL: fsck.fat"; fsck_ok=0; }
        rm -f "$out/fsck-$cname.part"
        [ $fsck_ok = 1 ] && [ $# = 2 ] && echo "  fsck.fat: clean"
        [ $fsck_ok = 1 ]
        exit
    fi
    dev=$(hdiutil attach -nomount -readonly "$img" | awk '$1 ~ /s[0-9]+$/ {d = $1} END {print d}')
    whole=${dev%s*}
    fsck_ok=1
    case $fs in ExFAT) fsck_exfat -n "$dev" >"$out/fsck-$cname.log" 2>&1 || { echo "  FAIL: fsck_exfat"; fsck_ok=0; } ;;
                *) fsck_msdos -n "$dev" >"$out/fsck-$cname.log" 2>&1 || { echo "  FAIL: fsck_msdos"; fsck_ok=0; } ;; esac
    detach "$whole"
    [ $fsck_ok = 1 ] && [ $# = 2 ] && echo "  macOS: fsck clean"
    [ $fsck_ok = 1 ]
)

# card_fsck, then the save file's bytes: 512 of them, starting with MAGIC,
# a run count at byte 8 (card_check NAME FS RUNS [/PATH/OF.SAV MAGIC]:
# /SDCARD.SAV and PCSAVE1)
card_check() { check_card "$@" || status=1; }
check_card() (
    cname=$1; fs=$2; runs=$3; save=${4:-/SDCARD.SAV}; magic=${5:-PCSAVE1}
    ok=1
    fsck_card "$cname" "$fs" quiet || ok=0
    img=$out/card-$cname.cdr
    mnt=$out/mnt-$cname
    mkdir -p "$mnt"
    if [ $have_hdiutil = 1 ]; then
        hdiutil attach -quiet -readonly -nobrowse -mountpoint "$mnt" "$img"
        file=$mnt$save
    else
        # (Linux: mtools copies the save out, the partition at its byte offset)
        file=$out/save-$cname.bin
        rm -f "$file"
        MTOOLS_SKIP_CHECK=1 mcopy -n -i "$img@@$(part_offset "$img")" "::$save" "$file" 2>/dev/null || true
    fi
    got=$(python3 -I -c 'import struct,sys; d=open(sys.argv[1],"rb").read(); print(len(d), d[:len(sys.argv[2])].decode(), struct.unpack_from("<I", d, 8)[0])' "$file" "$magic" 2>&1) || true
    [ $have_hdiutil = 0 ] || detach "$mnt"
    if [ "$got" = "512 $magic $runs" ]; then echo "  $([ $have_hdiutil = 1 ] && echo macOS || echo fsck.fat): fsck clean, $save is 512 bytes, run $runs"
    else echo "  FAIL: $save on the card: $got (wanted run $runs)"; ok=0; fi
    [ $ok = 1 ]
)

# test/b2b, made wrong on purpose: the model must fail it with PATTERN
# (b2b_fails NAME LIST_T BLANK_WRITES PATTERN [K]: K, its sound as 100
# writes of K bytes), and MAME see the gaps
b2b_fails() {
    o=$out/$1
    rm -rf "$o"; mkdir -p "$o"
    printf '%s\n' "$1"
    "$kit/test/host/build.sh" "$kit/test/b2b" "$o/run" 2>"$o/build.log" || { echo "  the Mac build FAILED"; status=1; return 0; }
    if PC_OUT=$o PC_END=500 PC_BACK_TO_BACK=1 PC_B2B_T=$2 PC_B2B_VB=$3 PC_B2B_PSG=${5:-0} "$o/run" >"$o/out.txt"; then
        echo "  FAIL: the model passed it"; status=1
    elif grep -q "$4" "$o/out.txt"; then
        echo "  the model fails it, as it should: $(grep -o "$4" "$o/out.txt" | head -1)"
    else
        echo "  FAIL: the model failed it for something else:"; head -3 "$o/out.txt" | sed 's/^/    /'; status=1
    fi
    if [ $have_mame = 1 ] && [ "$3" = 0 ]; then
        "$kit/tools/mame-replay.sh" "$o/lists.bin" "$o" 60 >"$o/mame.log" 2>&1 || true
        if grep -q ' [1-9][0-9]* of them followed by a wait' "$o/mame.log"; then
            echo "  MAME: $(grep -o '[0-9]* of them followed by a wait' "$o/mame.log")"
        else echo "  FAIL in MAME: no wait seen"; tail -3 "$o/mame.log" | sed 's/^/    /'; status=1; fi
    fi
}

# ---- the plugin in src/ (tools/new-plugin.py rewrites this part) ----
# Each run fails on any rule the models see (test/host/host.c). After a
# run's folder, add what your plugin's log must show, as grep -E patterns:
# its note ('note "Saved"'), PSG bytes ('psg 9F'), MIDI ('midi 90 3C'). A
# pattern that starts with ! must not show ('!psg.* F0').
# card() puts files of yours on a card image too, FILE=/PATH:
#   card "MS-DOS FAT32:MBRSPUD:fat32" "$out/game.rom=/GAMES/GAME.ROM"
# ---- the TI-99/4A ----
# The TI's ROMs aren't in the repository. TI99_BIOS=/path/to/ti99_4a.zip
# (MAME's set) runs the tests that need them; without it only ti99-nobios
# runs. The tests' cartridge is made here, from test/testcart.a99: two 8K
# banks that show which bank they read, the key, joystick 1 and a frame
# count, and beep while a key or fire is down.
ti_bios_ok() {
    [ -n "${TI99_BIOS:-}" ] && [ -f "$TI99_BIOS" ] && return 0
    echo "$1"; echo "  (skipped: no TI99_BIOS, the TI's ROMs as MAME's ti99_4a.zip)"; return 1
}
# the vendored core and the kit's files the plugin builds with
set -- --vendor '../vendor/ds994a/*.c' --include ../vendor/ds994a --src ../lib/tms9918/tms.c \
    --src ../lib/tms9918/mirror.c --src ../lib/ay2sn/ay2sn.c --src ../sdk/firmware/revc/sdk/swzip.c
if wanted ti99-nobios; then
    card "MS-DOS FAT32:MBRSPUD:nobios"
    PC_CARD=$out/card-nobios.cdr PC_END=2000 \
        run ti99-nobios "$kit/src" "$@" 'note "TI99: NEED /BIOS/TI99_4A.ZIP"' 'back to the menu'
fi
if wanted ti99; then
    if ti_bios_ok ti99; then
        # the title screen (its beep), any key, 1 for TI BASIC, then PRINT 2+2
        # typed once TI BASIC is ready (a key typed while it starts is lost,
        # as on a TI)
        card "MS-DOS FAT32:MBRSPUD:ti99" "$TI99_BIOS=/BIOS/ti99_4a.zip"
        keys=
        t=5500
        for u in 13 15 0C 11 17 2C 1F 2E 1F 28; do       # PRINT 2+2 (+ is shift =) and Enter
            case $u in 2E) keys="$keys $t:mods=02 $((t + 20)):keydown=$u $((t + 60)):keyup=$u $((t + 80)):mods=0" ;;
            *) keys="$keys $t:keydown=$u $((t + 60)):keyup=$u" ;; esac
            t=$((t + 150))
        done
        PC_CARD=$out/card-ti99.cdr PC_NEED0=/BIOS/ti99_4a.zip PC_END=9000 \
            PC_SCRIPT="2000:key=1 2200:key= 3300:key=1 3500:key= $keys 8900:snap=basic" \
            run ti99 "$kit/src" "$@" 'psg 80 05 9' 'note "TI99 BASIC 60/60' '!note "TI99:' 'back to the menu'
    fi
fi
if wanted ti99-cart; then
    if ti_bios_ok ti99-cart; then
        python3 -I "$kit/test/asm99.py" "$kit/test/testcart.a99" "$out/b0.bin" BANK=0 >/dev/null &&
        python3 -I "$kit/test/asm99.py" "$kit/test/testcart.a99" "$out/b1.bin" BANK=1 >/dev/null &&
        cat "$out/b0.bin" "$out/b1.bin" > "$out/TESTC.bin" &&
        python3 -I - "$out" <<'PY' || status=1
import sys, zipfile
out = sys.argv[1]
layout = """<?xml version="1.0" encoding="utf-8"?>
<romset version="1.0">
   <resources>
      <rom id="romfile" file="testc.bin"/>
      <rom id="rom2file" file="testd.bin"/>
   </resources>
   <configuration>
      <pcb type="paged">
         <socket id="rom_socket" uses="romfile"/>
         <socket id="rom2_socket" uses="rom2file"/>
      </pcb>
   </configuration>
</romset>
"""
with zipfile.ZipFile(out + '/testpaged.rpk', 'w', zipfile.ZIP_DEFLATED) as z:
    z.writestr('layout.xml', layout)
    z.write(out + '/b0.bin', 'testc.bin')
    z.write(out + '/b1.bin', 'testd.bin')
PY
        card "MS-DOS FAT32:MBRSPUD:ticart" "$TI99_BIOS=/BIOS/ti99_4a.zip" "$out/TESTC.bin=/TI99/TESTC.bin" \
            "$out/testpaged.rpk=/TI99/testpaged.rpk"
        # any key, 2 for the cart, then stick 1 up and right with fire: the
        # cart beeps at full volume (8E 0F: 440 Hz, 90)
        script="2000:key=1 2200:key= 4000:key=2 4200:key= 5000:joy=right+up+fire"
        PC_CARD=$out/card-ticart.cdr PC_NEED0=/BIOS/ti99_4a.zip PC_OPEN=/TI99/TESTC.bin PC_END=5600 PC_SCRIPT=$script \
            run ti99-cart "$kit/src" "$@" 'note "TI99 TEST 60/60' 'psg 8E 0F 90' 'back to the menu'
        PC_CARD=$out/card-ticart.cdr PC_NEED0=/BIOS/ti99_4a.zip PC_OPEN=/TI99/testpaged.rpk PC_END=5600 PC_SCRIPT=$script \
            run ti99-cart-rpk "$kit/src" "$@" 'note "TI99 TESTPAGED 60/60' 'psg 8E 0F 90' 'back to the menu'
    fi
fi
if wanted ti99-usb; then
    if ti_bios_ok ti99-usb; then
        # a USB pad's left button (ENTER) past the title, - for TI BASIC, then
        # 1, 0 and Enter typed on a keyboard
        card "MS-DOS FAT32:MBRSPUD:tiusb" "$TI99_BIOS=/BIOS/ti99_4a.zip"
        PC_CARD=$out/card-tiusb.cdr PC_NEED0=/BIOS/ti99_4a.zip PC_END=7000 \
            PC_SCRIPT="1500:pad=west 1700:pad= 3300:pad=minus 3500:pad= 5500:keydown=1E 5560:keyup=1E 5700:keydown=27 5760:keyup=27 5900:keydown=28 5960:keyup=28 6900:snap=usb" \
            run ti99-usb "$kit/src" "$@" 'usb: the port is a host' 'note "TI99 BASIC 60/60' 'back to the menu'
    fi
fi
# ti99sim's .ctg: the test cartridge's two banks packed both ways ti99sim
# packs them (version 1 by runs, version 2 by LZW), each opened from the menu
if wanted ti99-ctg; then
    if ti_bios_ok ti99-ctg; then
        python3 -I "$kit/test/asm99.py" "$kit/test/testcart.a99" "$out/b0.bin" BANK=0 >/dev/null &&
        python3 -I "$kit/test/asm99.py" "$kit/test/testcart.a99" "$out/b1.bin" BANK=1 >/dev/null &&
        python3 -I - "$out" <<'PY' || status=1
import sys
out = sys.argv[1]

def lzw(data):
    # GIF/compress LZW as ti99sim writes it: high bit first, 9 to 15 bits,
    # 256 clears, 257 ends, 258 the first free code
    nbits, mask, acc, nacc, buf = 9, 511, 0, 0, bytearray()
    def put(c):
        nonlocal acc, nacc
        acc = (acc << nbits) | c
        nacc += nbits
        while nacc >= 8:
            nacc -= 8
            buf.append((acc >> nacc) & 255)
        acc &= (1 << nacc) - 1
    table, free = {}, 258
    put(256)
    w = data[0]
    for k in data[1:]:
        if (w, k) in table:
            w = table[(w, k)]
            continue
        put(w)
        table[(w, k)] = free
        free += 1
        if free - 1 > mask and nbits < 15:
            nbits, mask = nbits + 1, mask << 1 | 1
        w = k
    put(w)
    if free > mask and nbits < 15:      # (the reader adds an entry before the end code)
        nbits, mask = nbits + 1, mask << 1 | 1
    put(257)
    if nacc:
        buf.append((acc << (8 - nacc)) & 255)
    return bytes(buf)

banks = [open(out + "/b0.bin", "rb").read(), open(out + "/b1.bin", "rb").read()]
for name, version in (("TESTV1", 0x10), ("TESTV2", 0x20)):
    f = bytearray(("TI-99/4A Module - " + name + "\n\x1a").encode().ljust(80, b"\0"))
    f += bytes([version, 0, 0])                 # the version, CRU 0: a cartridge
    for region, half in ((6, 0), (7, 0x1000)):  # >6000 and >7000, two banks each
        f += bytes([region, 2])                 # 2 banks (version 2 counts in powers: 2^(2-1))
        for b in banks:
            part = b[half:half + 0x1000].ljust(0x1000, b"\0")
            f.append(2)                         # ROM
            if version == 0x10:
                f += (0x1000).to_bytes(2, "little") + part      # one run of 4K as it is
            else:
                z = lzw(part)
                f += len(z).to_bytes(2, "big") + z
    open(out + "/" + name + ".ctg", "wb").write(f)
PY
        card "MS-DOS FAT32:MBRSPUD:tictg" "$TI99_BIOS=/BIOS/ti99_4a.zip" "$out/TESTV1.ctg=/TI99/TESTV1.ctg" \
            "$out/TESTV2.ctg=/TI99/TESTV2.ctg"
        script="2000:key=1 2200:key= 4000:key=2 4200:key= 5000:joy=right+up+fire"
        PC_CARD=$out/card-tictg.cdr PC_NEED0=/BIOS/ti99_4a.zip PC_OPEN=/TI99/TESTV1.ctg PC_END=5600 PC_SCRIPT=$script \
            run ti99-ctg-v1 "$kit/src" "$@" 'note "TI99 TESTV1 60/60' 'psg 8E 0F 90' 'back to the menu'
        PC_CARD=$out/card-tictg.cdr PC_NEED0=/BIOS/ti99_4a.zip PC_OPEN=/TI99/TESTV2.ctg PC_END=5600 PC_SCRIPT=$script \
            run ti99-ctg-v2 "$kit/src" "$@" 'note "TI99 TESTV2 60/60' 'psg 8E 0F 90' 'back to the menu'
    fi
fi
# Disks: TI's disk controller ROM from TI99_DISK_ROM (ti99sim's ti-disk.ctg
# or MAME's ti99_fdc.zip), a blank disk opened from the menu, and in TI
# BASIC a program typed, saved to DSK1, cleared, loaded back and run. The
# disk on the card must have it afterwards. Without the ROM, the disk must
# say so on the TV.
ti_type() {     # ti_type MS TEXT: a USB keyboard's keys for TEXT, from MS on (\n: Enter)
    python3 -I - "$1" "$2" <<'PY'
import sys
t, out = int(sys.argv[1]), []
shifted = {'"': 0x34, '#': 0x20, '$': 0x21, '+': 0x2E}
plain = {' ': 0x2C, '\n': 0x28, '.': 0x37, ',': 0x36, '=': 0x2E}
for ch in sys.argv[2].replace('\\n', '\n'):
    c = ch.lower()
    if 'a' <= c <= 'z': u, sh = 0x04 + ord(c) - 97, False
    elif '1' <= c <= '9': u, sh = 0x1E + ord(c) - 49, False
    elif c == '0': u, sh = 0x27, False
    elif ch in shifted: u, sh = shifted[ch], True
    else: u, sh = plain[ch], False
    if sh: out += ['%d:mods=02' % t, '%d:keydown=%02X' % (t + 20, u), '%d:keyup=%02X' % (t + 60, u), '%d:mods=0' % (t + 80)]
    else: out += ['%d:keydown=%02X' % (t, u), '%d:keyup=%02X' % (t + 60, u)]
    t += 900 if ch == '\n' else 150
print(' '.join(out))
PY
}
if wanted ti99-disk; then
    if ti_bios_ok ti99-disk; then
        # a formatted, empty disk: 360 sectors, the volume's sectors 0 and 1 in use
        python3 -I - "$out/Work_1.dsk" <<'PY' || status=1
import sys
v = bytearray(256)
v[0:10] = b"WORK      "
v[10:12] = (360).to_bytes(2, "big")
v[12], v[13:16], v[16], v[17], v[18], v[19] = 9, b"DSK", 0x20, 40, 1, 1
v[0x38] = 3                                     # the bitmap: sectors 0 and 1
v[0x38 + 45:0x38 + 200] = b"\xff" * 155         # past the disk's end
open(sys.argv[1], "wb").write(bytes(v) + bytes(256) + b"\xe5" * (256 * 358))
PY
        card "MS-DOS FAT32:MBRSPUD:tinorom" "$TI99_BIOS=/BIOS/ti99_4a.zip" "$out/Work_1.dsk=/TI99/Work_1.dsk"
        PC_CARD=$out/card-tinorom.cdr PC_NEED0=/BIOS/ti99_4a.zip PC_OPEN=/TI99/Work_1.dsk PC_END=2000 \
            run ti99-disk-norom "$kit/src" "$@" 'note "TI99: NEED /BIOS/TI-DISK.CTG"' 'back to the menu'
        if [ -n "${TI99_DISK_ROM:-}" ] && [ -f "$TI99_DISK_ROM" ]; then
            rom=/BIOS/$(basename "$TI99_DISK_ROM")
            card "MS-DOS FAT32:MBRSPUD:tidisk" "$TI99_BIOS=/BIOS/ti99_4a.zip" "$TI99_DISK_ROM=$rom" "$out/Work_1.dsk=/TI99/Work_1.dsk"
            keys="$(ti_type 5500 '10 PRINT "HELLO DISK"\nSAVE DSK1.HELLO\n') $(ti_type 14000 'NEW\nOLD DSK1.HELLO\n') $(ti_type 20000 'RUN\n')"
            PC_CARD=$out/card-tidisk.cdr PC_NEED0=/BIOS/ti99_4a.zip PC_OPEN=/TI99/Work_1.dsk PC_END=24000 \
                PC_SCRIPT="2000:key=1 2200:key= 3300:key=1 3500:key= $keys 23900:snap=disk" \
                run ti99-disk "$kit/src" "$@" 'note "TI99 BASIC 60/60' '!note "TI99:' 'back to the menu'
            # the disk on the card: HELLO in its directory, a program with the line in it
            fsck_card tidisk "MS-DOS FAT32" quiet || status=1
            mnt=$out/mnt-tidisk
            mkdir -p "$mnt"
            if [ $have_hdiutil = 1 ]; then
                hdiutil attach -quiet -readonly -nobrowse -mountpoint "$mnt" "$out/card-tidisk.cdr"
                dsk=$mnt/TI99/Work_1.dsk
            else
                dsk=$out/Work_1-back.dsk
                MTOOLS_SKIP_CHECK=1 mcopy -n -i "$out/card-tidisk.cdr@@$(part_offset "$out/card-tidisk.cdr")" "::/TI99/Work_1.dsk" "$dsk" 2>/dev/null || true
            fi
            got=$(python3 -I - "$dsk" <<'PY' 2>&1
import sys
d = open(sys.argv[1], "rb").read()
s = d[256] << 8 | d[257]                        # the first file's header sector
h = d[s * 256:s * 256 + 256]
first = h[28] | (h[29] & 15) << 8               # its first data sector
print(len(d), h[:10].decode().strip(), "PROGRAM" if h[12] & 1 else "?", b"HELLO DISK" in d[first * 256:first * 256 + 256])
PY
) || true
            [ $have_hdiutil = 0 ] || detach "$mnt"
            if [ "$got" = "92160 HELLO PROGRAM True" ]; then echo "  the disk on the card: HELLO saved, the same size, fsck clean"
            else echo "  FAIL: the disk on the card: $got"; status=1; fi
        else
            echo "  (ti99-disk skipped: no TI99_DISK_ROM, TI's disk controller ROM as ti-disk.ctg or ti99_fdc.zip)"
        fi
    fi
fi
set --
# ---- the examples ----
# (left out with examples/: tools/new-plugin.py --examples keeps them)

[ $status = 0 ] && if [ $have_mame = 1 ]; then echo "all checks passed (pictures: $out/*/screen.png)"
else echo "all checks passed on the models, with no MAME step (above: why) (pictures: $out/*/screen.png)"; fi
exit $status
