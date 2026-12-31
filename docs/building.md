# Building the firmware

Run the commands on this page from the main folder of the project.

You need:

1. [Python 3](https://www.python.org/downloads/).
2. The [Arm GNU Toolchain](https://developer.arm.com/downloads/-/arm-gnu-toolchain-downloads), version **15.3.rel2**, for `arm-none-eabi`. On Windows, that's `arm-gnu-toolchain-15.3.rel2-mingw-w64-x86_64-arm-none-eabi.zip`. Other versions may work, but the firmware was only tested with this one.

Unpack the toolchain into a folder named `toolchain` in the main folder, so that `toolchain\bin\arm-none-eabi-gcc.exe` or `toolchain\<any name>\bin\arm-none-eabi-gcc.exe` exists. Then run:

```powershell
python build.py
```

The result is `build\hunter113.bin`, 26,728 bytes: as big as the official firmware, with the unused end filled with `0xFF`. An unchanged build has this sha256:

```
02be718eaaf9b5ae09fcf26c60fe89ac058ee796a6b15a2245e15aa2f2637e95
```

The image contains a checksum of itself, for our [own bootloader](bootloader.md#the-firmware-check). The official one ignores it. If you change bytes in the finished file, the checksum is wrong, so change the source instead.

A `toolchain` folder next to the main folder works too. If the toolchain is somewhere else, use `--toolchain FOLDER` or set `ARM_GNU_TOOLCHAIN`.

## The diagonals

How much the diagonals are boosted is set by `CORNER_COEFF` in `src/input.c`. It is 0.30; the official firmware has 0.11, and 0 is no boost. If you change it, build again, and give `calibrate.py` the same number with `--corner`.

## The release zip

```powershell
python release.py
```

This makes `release\hunter-xbox-dongle-firmware.zip`, with the project's files and the built firmware and bootloader. It needs git, and builds everything from a copy of the files that go into the zip.

If you changed the firmware, put its new sha256 on this page first. The script stops if it isn't here, and says what it has to be. Commit first too: changed files go into the zip as they are, but new files that git doesn't know are left out.

## What is different from the official firmware

The modes for a PS4 and for an Xbox 360 console are left out. The Xbox 360 controller for the PC is still there.

Fixed:

- **Idle stick:** without a linked controller, the official firmware could report the left stick pushed up and left. A button held when the link dropped could also stay pressed.
- **Delay:** the official firmware passed on each radio packet only when the next one arrived, so everything came one packet late.
- **Stretched sticks:** the official firmware stretches the sticks by up to 1.27, so full speed comes at 79 % push. Here the main directions are passed on 1:1.
- **Rumble on the Xbox:** the big motor follows the strength that the game asks for. In the official firmware, rumble that came in a control request was always at full strength, and rumble that came as an output report was ignored.
- **D-pad pressure on a PC:** as a normal gamepad, the dongle reports how hard "right" is pressed. The official firmware reports "up" there.
- **Blank answers:** programs that ask "what is pressed now?" get the real state. The official firmware always answers "nothing".
- **Too much USB data:** data that is longer than expected, or comes when it is not expected, no longer overwrites other memory.

Changed or new:

- **Controller S:** the dongle tells the Xbox that it is a Controller S, and has its USB ID, 045E:0289. The official firmware says it is the first, big controller, the "Duke", and has the ID FFFF:FFFF.
- **USB names:** a computer shows the dongle as "Hunter Xbox dongle", with "(PC mode)" or "(360 mode)" in the other modes, by "Hunter Xbox open firmware". The official firmware uses names like "MIC" and "ShanWan".
- **Buttons that change the mode:** Home + A, B or X, see [PC mode](pc-mode.md#the-buttons). In the official firmware they are Back + A and Home alone, which can happen by accident in a game.
- **Stick correction:** a [correction](calibration.md) at the end of the flash is used, if there is one.
- **Updates and modes from the computer:** `flash.py` can start an update in every USB mode, without the controller, and [switch the mode](pc-mode.md). An Xbox never sends these commands.
