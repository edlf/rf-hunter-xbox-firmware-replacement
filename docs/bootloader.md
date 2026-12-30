# Our own bootloader

Run the commands on this page from the main folder of the project.

The bootloader is the first 4 KB of the dongle's flash. It starts the firmware and writes updates. **You don't need to replace it:** the official one works with this firmware. This one does the same job with open source code, from the folder `bootloader`.

> **Status: replaced on two real dongles, with `flash.py` (2026-12-30).** Afterwards the new bootloader wrote the firmware back, and the dongle switched to update mode and back again, also with the whole flash read. It works on an original Xbox. An update from an earlier build of it worked too. That it stops damaged firmware was only tested in an emulator. A power cut during the installation was only tested in an emulator, and so was pin 1.3. The rescue with an ST-Link hasn't been tried.

## The risk

With a normal update you can always try again, because the bootloader stays. Here it doesn't. If something goes wrong, the dongle may not start any more, not even in update mode. Then only a programmer that is wired to the board can repair it.

So before you replace the bootloader:

1. Connect an ST-Link to the test points on the board. According to the [hunterfix project](https://github.com/turai/rf-hunter-firmware-fix), 18 is SWCLK and 19 is SWDIO; GND is needed too. The board runs at about 3 V: put 100 to 500 ohm in series with both signals, and don't connect the 3.3 V of the ST-Link.
2. Read the whole flash (32 KB at `0x08000000`) and save it. Never choose "unlock" or "mass erase": that deletes everything.

If you can't read the flash that way, don't replace the bootloader.

## Does the chip allow it?

```powershell
python build.py --bootloader
```

```powershell
python flash.py bootloader --test
```

This writes a small program in the place of the firmware. It clears 8 bits of the bootloader that are never used, one in each page, and erases nothing there. Then the tool reads back which ones changed, and puts the firmware back. The bootloader works the same with these bits cleared, and it can still be replaced.

On the two dongles that were tested, the chip allowed writing and erasing.

## Replacing it

```powershell
python build.py --bootloader
```

```powershell
python flash.py bootloader
```

The second command saves a backup, asks, and writes an installer in the place of the firmware. The installer replaces the bootloader and starts it, and then the tool puts `build\hunter113.bin` back. The stick correction stays.

The installer only replaces the official bootloader that it knows, or an older one of ours. First it clears one unused bit in each of the 8 pages, to see whether the chip lets it write there. If that fails, the old bootloader stays and still works, and `python flash.py` puts the firmware back.

If the power fails while the installer runs:

| When | What happens |
|---|---|
| Before the first page is erased | The old bootloader starts the installer again, or waits in update mode. |
| While the first page is erased and written, a small part of a second | **The dongle may not start any more.** |
| After that | The new first page starts the installer again, and it finishes. |

Afterwards, run `python flash.py bootloader` again: it continues where it stopped.

The tool has no command to go back to the official bootloader. That needs the ST-Link and your backup.

## What is different

- It answers the same packets, so `flash.py` and pin 1.3 work as before. It hasn't been tried with the official updater.
- A packet that was sent twice does no harm, so a lost answer doesn't stop an update.
- It refuses to write to itself.
- It doesn't start damaged firmware, see below.

## The firmware check

At every start, the bootloader compares the firmware with the checksum that `build.py` puts into it (a CRC-32 over the whole image). If it doesn't match, the dongle stays in update mode, and `python flash.py` repairs it. This takes roughly 10 ms, worked out from the number of instructions.

- Firmware without a checksum, like the official one, starts without this check.
- The stick correction isn't part of it.
- It can't find firmware that is complete but doesn't work, for example after a mistake in the code.

## Updating our own bootloader

The same command replaces an older version of ours. The first page is the same in every version, so it is never erased, and a power cut does no harm at any moment: the installer continues at the next start. What remains is the risk that the new version itself doesn't work.
