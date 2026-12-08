# CLAUDE.md

This folder is a Parrot Cart plugin: a program for the RP2350 chip in
Parrot Cart, the ColecoVision SD cartridge, built into one `.CVP` file.
It started as a copy of the starter kit,
<https://github.com/plasticbugs/parrot-plugin-template>.

Use the `parrot-cart-plugin` skill in `.claude/skills/` for writing,
testing and releasing the plugin. It explains how a plugin works, the
rules the cart depends on, and how to check your work in the simulator.

## Commands

```sh
cmake -B build -G Ninja -DPICO_SDK_PATH=$HOME/pico-sdk && ninja -C build   # build/NAME.CVP
# the simulator needs the core and the kit's files (README.md, "Testing"):
SIM="--vendor ../vendor/ds994a/*.c --include ../vendor/ds994a --src ../lib/tms9918/tms.c --src ../lib/tms9918/mirror.c --src ../lib/ay2sn/ay2sn.c --src ../sdk/firmware/revc/sdk/swzip.c"
set -f; sim/run.sh src $SIM --headless --strict --card CARD --ms 6000 --shot /tmp/shot.png; set +f
TI99_BIOS=/path/to/ti99_4a.zip TI99_DISK_ROM=/path/to/ti-disk.ctg test/run.sh ti99-nobios ti99 ti99-cart ti99-usb ti99-ctg ti99-disk   # models + MAME
python3 tools/tosec2rpk.py OUT "TOSEC/Command Modules"   # TOSEC's cartridge zips as .rpk files
tools/armcount/build.sh ... test/bench.c ...   # the cart's speed: the command is in test/bench.c
tools/loudness.sh src 30 "300:key=1 400:key="   # how loud: OK or FAIL next to cartridges (docs/testing.md)
python3 tools/wavlevel.py cart.wav plugin.wav   # how loud, next to a cartridge you recorded
python3 tools/listlevel.py lists.bin             # how loud, without MAME's BIOS
python3 tools/armcount/armcount.py bench.elf    # fast enough on the cart's M33 (docs/testing.md)
python3 .claude/skills/parrot-cart-plugin/scripts/check-release.py         # before a release
```

## Layout

- `CMakeLists.txt`: the `cvcart_plugin()` line holds the ID, name,
  version, icon and README, and `cvcart_features()` the USB features.
- `src/`: the plugin. `vendor/ds994a/`: the TI's CPU and I/O chip
  (`VENDORED.md`). The TI's ROMs are never in the repository: the tests
  take them from `TI99_BIOS`, and make their cartridge from
  `test/testcart.a99`.
- `sdk/`: a copy of the cart's SDK. Don't edit it, because
  `tools/update-sdk.sh` replaces it. Its `firmware/revc/sdk/README.md` and
  headers are the API reference.
- `docs/`: the manual. [`examples/`](https://github.com/plasticbugs/parrot-plugin-template/tree/main/examples/): one small plugin for each thing a
  plugin can do (left out of a plugin made by `tools/new-plugin.py`
  unless it was given `--examples`).
- `sim/`, `test/`: the simulator and the models the tests run against.
  `lua/`: the Lua runtime.

## Don't

- Don't edit `sdk/`, and don't touch core 1 or the cart's flash from the
  plugin. Don't set the clock in the plugin's code. A plugin that can't
  keep up at 150 MHz can ask for 200 with `CLOCK 200` in `cvcart_plugin()`
  (`sdk/firmware/revc/sdk/CLOCK.md`).
- Never commit games, ROMs, BIOS images, saves or built `.CVP` files.
- Don't tag, push, make releases or open issues for the user unless they
  ask. Get everything ready and give them the commands.
- Run MAME headless only, the way `tools/mame-replay.sh` does.
