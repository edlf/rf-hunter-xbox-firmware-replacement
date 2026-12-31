# Hunter Xbox dongle firmware

Replacement firmware, written in C, for the original Xbox dongle of the Retro Fighters Hunter controller (BM-618F). It replaces the official V4.0.4 and is built entirely from the source here, which was rewritten from the official firmware by reverse engineering. A tool to back up and flash the dongle is included.

> **Status: works on two real dongles, tested on an original Xbox (2026-12-30), and one of them on a PC too.** Long-term use is untested. The final build ran there with our [own bootloader](docs/bootloader.md), which is optional. With the official bootloader, the build just before it started on a PC; on an Xbox, only an older build has run that way. The flash tool has backed up, written and checked both; `restore` was only tested against a simulated one. Read [the risk](docs/flashing.md#the-risk) before you flash.

On a PC, the dongle can be a normal gamepad or an [Xbox 360 controller](docs/pc-mode.md#the-buttons). The modes of the official firmware for a PS4 and for an Xbox 360 console are left out. [What else is different](docs/building.md#what-is-different-from-the-official-firmware) is on the page about building.

| | |
|---|---|
| `src`, `include`, `ld` | the firmware |
| `bootloader` | our own bootloader, [optional](docs/bootloader.md) |
| `build.py` | builds it |
| `flash.py` | backs up, flashes and restores the dongle |
| `calibrate.py` | measures the sticks and corrects directions that stop short |
| `release.py` | makes the [release zip](docs/building.md#the-release-zip) |
| `docs` | the instructions |

## Quick start

You need Windows and [Python 3](https://www.python.org/downloads/).

1. Build the firmware. **Skip this step if you downloaded a release:** the built firmware is already in the `build` folder. Building needs the Arm GNU Toolchain 15.3.rel2 ([where to put it](docs/building.md)).

   ```powershell
   python build.py
   ```

2. Plug the dongle into the computer and flash it. Read [Flashing the dongle](docs/flashing.md) first, above all [the risk](docs/flashing.md#the-risk):

   ```powershell
   python flash.py
   ```

## Instructions

| Page | What's in it |
|---|---|
| [Building the firmware](docs/building.md) | the toolchain, the build, and what is different from the official firmware |
| [Flashing the dongle](docs/flashing.md) | backup, flashing, what to do if reading fails, interrupted writes, the risk |
| [PC mode](docs/pc-mode.md) | switching between Xbox and PC mode from the computer |
| [Sticks that don't reach the edge](docs/calibration.md) | measuring and correcting the sticks |
| [Our own bootloader](docs/bootloader.md) | optional: what it does, replacing the official one, and why that is risky |
| [Changing the code](docs/changing-the-code.md) | what to watch out for |

## Credits

The [hunterfix](https://github.com/turai/rf-hunter-firmware-fix) project by turai (GPL-3.0) worked out how to enter update mode and read the flash, and found several of the bugs fixed here. The stick calibration follows its idea and way of measuring.

This project isn't made or supported by Retro Fighters.

## Licence

[GPL-3.0](LICENSE)

The built firmware also contains a few routines of the Arm GNU Toolchain's libraries: arithmetic from libgcc (GPL-3.0 with the GCC Runtime Library Exception), and sine and square root from newlib, which come with this notice:

> Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved.
>
> Developed at SunPro, a Sun Microsystems, Inc. business. Permission to use, copy, modify, and distribute this software is freely granted, provided that this notice is preserved.
