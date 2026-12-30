# Flashing the dongle

Run the commands on this page from the main folder of the project.

`flash.py` works on Windows and needs only Python.

1. Unplug the dongle from the Xbox and plug it into the computer. The cable must carry data.
2. Run:

   ```powershell
   python flash.py
   ```

3. The first time, the tool asks you to turn the controller on, wait until it is linked, and hold **Back + A** for about 5 seconds. The official firmware only takes the update command after that. (This firmware uses [Home + A](pc-mode.md) instead.) Once this firmware is in the dongle, you don't need the controller: the tool switches it to update mode by itself. If the dongle has been plugged in for a while, the tool may ask you to unplug it and plug it in again, because Windows stops passing requests on to it in Xbox mode.

**Only the Xbox dongle:** the tool refuses the Hunter PC dongle and doesn't send it anything that changes it. The two have different chips, and also different USB IDs in update mode, so the PC dongle can't get this firmware by mistake.

The tool saves a backup, asks before it writes, and reads everything back afterwards. A [stick correction](calibration.md) in the dongle stays there. Backups go into the `backups` folder. **Keep the first one: it is your official firmware**, and it isn't included in this project.

| Command | What it does |
|---|---|
| `python flash.py` | back up, write `build\hunter113.bin`, check it |
| `python flash.py flash IMAGE` | the same with another image |
| `python flash.py backup` | only save what is in the dongle |
| `python flash.py restore FILE` | write the firmware from a backup back, never the bootloader |
| `python flash.py calibration` | put the [stick correction](calibration.md) on the dongle |
| `python flash.py mode pc` | switch the dongle to PC mode |
| `python flash.py mode xbox` | switch it back to Xbox mode |
| `python flash.py enter` | only put the dongle in update mode |
| `python flash.py exit` | leave update mode, change nothing |
| `python flash.py --no-read flash IMAGE` | write without a backup or a check, see below |

It's a good idea to run `python flash.py backup` first. It tests the connection without writing any firmware.

## If reading fails

The bootloader sometimes loses an answer, so the tool asks again a few times. If it still fails, nothing has been changed: unplug the dongle, plug it in again, and run the same command again. If it never works, you can write without reading, with the same steps as the official updater:

```powershell
python flash.py --no-read flash
```

There is then **no backup and no comparison afterwards**, only the dongle's confirmation of each packet. Before you use it, have the official V4.0.4 updater from Retro Fighters ready, because that's how you get the official firmware back.

## If the write is interrupted

Unplug the dongle, plug it in again, and run the same command again, or `restore` with your backup. Without a backup, the official updater also works. An update never writes to the bootloader, and it stays in update mode until a write is finished.

## The risk

It is the firmware that takes the update command and starts update mode. If a **complete** image is written but doesn't run, there is no known way back over USB. The way in is then the debug port (SWD) on the back of the dongle's board, which needs soldering: test point 18 is SWCLK, 19 is SWDIO, plus GND. The [hunterfix README](https://github.com/turai/rf-hunter-firmware-fix#bricked-dongle-swd) describes it, including the voltage to watch out for. Its repair steps are untested.

There may be an easier way: according to its code, the bootloader also stays in update mode if pin 1.3 of the chip is connected to ground while the dongle is plugged in. We haven't found out where that pin is on the board, and haven't tried it.
