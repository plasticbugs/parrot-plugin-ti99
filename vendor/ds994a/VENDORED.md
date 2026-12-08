# vendor/ds994a

The TI-99/4A's TMS9900 CPU and TMS9901 I/O chip from DS99/4a by Dave
Bernazzani (wavemotion-dave), <https://github.com/wavemotion-dave/DS994a>,
as ported to the Raspberry Pi Pico in pico-994A by Frank Hoedemakers,
<https://github.com/PicoPlus-devel/pico-994A>, commit
6feaa36e4b17168714809db8360c7984f143af8c (2026-12-02).

| File | From pico-994A |
|---|---|
| `tms9900.c`, `tms9900.h`, `tms9900.inc` | `ti99/cpu/tms9900/` |
| `tms9901.c`, `tms9901.h` | `ti99/cpu/tms9900/` |
| `DS994a-README.md` | `ti99/DS994a-README.md`, DS994a's own readme |
| `LICENSE-pico-994A` | `LICENSE` |

Their terms are DS994a's (`LICENSE-pico-994A`, and each file's header):
free to copy and change, never for profit, with the copyright notice kept
and wavemotion-dave thanked. Parts of the CPU core come from Classic99 by
Mike Brent, used with his permission.

## What changed

Only the includes. The pico-994A headers for its own platform and for the
parts this plugin leaves out are replaced by `ti99_port.h` (in `src/`),
which has the types, the settings the core reads, and the video, sound
and peripheral calls it makes:

- `tms9900.c`: `ti99_compat.h`, `ti99_fileio.h`, `ti99.h`, `SAMS.h`,
  `disk.h`, `pcode.h`, `tms9918a.h`, `speech.h`, `sn76496_shim.h`,
  `<stdio.h>` and `<ctype.h>` out; `ti99_port.h` in.
- `tms9901.c`: `ti99_compat.h`, `ti99_fileio.h`, `disk.h`, `pcode.h`,
  `SAMS.h`, `cassette.h`, `<stdio.h>`, `<stdlib.h>` and `<ctype.h>` out;
  `ti99_port.h` in.
- `tms9901.h`: `ti99_compat.h` is now `ti99_port.h`.

The code itself is as it was. One thing about it the plugin works
around in `src/ti99.c`: `TMS9900_Run()` compares the cycle count as a
plain 32-bit number, which would wrap after 24 minutes at 3 MHz, so the
plugin counts the cycles from each frame's start.

## What was left out

- DS994a's TMS9918A, from ColEM by Marat Fayzullin. The kit's
  `lib/tms9918` is the TI's video chip here, mirrored to the
  ColecoVision's own.
- pico-994A's SN76496, from SMS Plus (GPL). The TI's sound chip is the
  console's, so its bytes go through the kit's `lib/ay2sn`.
- The disk controller (partly Classic99's). The plugin has its own,
  `src/tifdc.c`, behind the calls the core makes for it
  (`ReadTICCRegister()`, `WriteTICCRegister()` and the CRU bits at >1100,
  declared in `ti99_port.h`). None of pico-994A's `disk.c` is used.
- SAMS, the p-code card, the cassette and the speech synthesizer:
  `ti99_port.h` answers for them as if they weren't there.
- pico-994A's cartridge loader (`rpk.c`, lowzip, yxml) and its front end.
  `src/tiload.c` is the plugin's own, on the SDK's `swzip`.
