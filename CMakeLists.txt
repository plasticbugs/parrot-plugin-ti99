# TI-99/4A: a Texas Instruments TI-99/4A on the ColecoVision, with a USB keyboard as its keyboard and USB pads as its joysticks.
#
#   cmake -B build -G Ninja -DPICO_SDK_PATH=$HOME/pico-sdk
#   ninja -C build                     -> build/TI99.CVP
#
# and copy the .CVP into the card's /PLUGINS folder (docs/getting-started.md).
# Made by tools/new-plugin.py.
cmake_minimum_required(VERSION 3.13)
include(cmake/parrotcart.cmake)
project(ti_99_4a C CXX ASM)
parrotcart_init()

# The same source makes the same file, whenever and wherever it's built (your
# Mac today, GitHub's release build tomorrow): __DATE__ and __TIME__ come from
# SOURCE_DATE_EPOCH, fixed here (2026-12-06).
set(BUILD_EPOCH 1796515200)
set(CMAKE_C_COMPILER_LAUNCHER ${CMAKE_COMMAND} -E env SOURCE_DATE_EPOCH=${BUILD_EPOCH})
set(CMAKE_CXX_COMPILER_LAUNCHER ${CMAKE_COMMAND} -E env SOURCE_DATE_EPOCH=${BUILD_EPOCH})

add_executable(ti_99_4a src/main.c src/ti99.c src/tikeys.c src/tiload.c src/tictg.c src/tifdc.c src/tidisk.c
               src/tiauto.c src/timenu.c)

# The TI-99/4A's CPU and its I/O chip: DS994a's (vendor/ds994a/VENDORED.md).
# Its video and sound chips are the kit's: lib/tms9918 mirrors the TI's
# TMS9918A to the console's, lib/ay2sn passes its sound chip's bytes on.
set(TI_CORE vendor/ds994a/tms9900.c vendor/ds994a/tms9901.c)
set(TI_LIBS ${PARROTCART_DIR}/lib/tms9918/tms.c ${PARROTCART_DIR}/lib/tms9918/mirror.c
            ${PARROTCART_DIR}/lib/ay2sn/ay2sn.c)
target_sources(ti_99_4a PRIVATE ${TI_CORE} ${TI_LIBS} ${PARROTCART_SDK}/sdk/swzip.c)
target_include_directories(ti_99_4a PRIVATE src vendor/ds994a)
# the emulator's hot files at -O3, each file's variables reached from one
# base (no -fdata-sections); the vendored core with its warnings off; the
# loader small
set_source_files_properties(${TI_CORE} PROPERTIES COMPILE_OPTIONS "-O3;-fno-data-sections;-w")
set_source_files_properties(${TI_LIBS} src/ti99.c PROPERTIES COMPILE_OPTIONS "-O3;-fno-data-sections")
# the loader, the disks and their menu small; the disk controller is called
# only while the TI uses a disk
set_source_files_properties(src/tiload.c src/tictg.c src/tifdc.c src/tidisk.c src/tiauto.c src/timenu.c src/main.c
                            ${PARROTCART_SDK}/sdk/swzip.c PROPERTIES COMPILE_OPTIONS "-Os")
parrotcart_frames(ti_99_4a CONTROLLER2)   # a whole picture every TV frame: the frame kernel,
                                  # reading the console's controller 2 too (cvf_input2)

# The features (docs/features.md). Each one links its code, sets up the
# USB port with only what it needs, and puts its flag in the .CVP's USES:
#   PADS KEYBOARD MOUSE MIDI_IN   the USB port as a host, through a powered hub
#   MIDI_OUT                      the USB port as a MIDI device, on a computer
#   PSRAM                         the 8 MB PSRAM
#   CARD                          the card: files and saves (a plugin with
#                                 OPENS needs it to read its file)
# To add one later, add its word here and its code to src/main.c.
cvcart_features(ti_99_4a PADS KEYBOARD PSRAM CARD)

# The plugin (docs/plugin-rules.md): the ID is yours for good; the version
# is the release's tag without its v.
cvcart_plugin(ti_99_4a ID parrotcart.ti99 NAME "TI-99/4A" VERSION 0.2.1 BY "Parrot Cart"
              ICON src/icon.txt README CART-README.md FILE TI99.CVP
              HOME /TI99 OPENS .rpk .bin .ctg .dsk FILE_ICON src/file_icon.txt
              USES standalone NEEDS /BIOS/ti99_4a.zip)
