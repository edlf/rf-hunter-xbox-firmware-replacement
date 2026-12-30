# Sticks that don't reach the edge

Run the commands on this page from the main folder of the project.

On some controllers, a stick stops short in one direction, so you never get full speed there. `calibrate.py` measures how far each stick goes left, right, up and down, and works out a correction.

1. The dongle must run this firmware. Plug it into the computer.
2. Run this, hold Home + A on the controller when it asks, and follow the instructions:

   ```powershell
   python calibrate.py
   ```

3. If a direction stops short, it saves the correction in `calibration.txt`. Put it on the dongle:

   ```powershell
   python flash.py calibration
   ```

Only directions that stop short are changed, and by no more than 50 %. The correction fits the controller you measured. It can't bring back small movements that the controller itself ignores.

You can measure again at any time: the correction in the dongle is switched off while `calibrate.py` runs. To remove it, run `python flash.py calibration none` and delete `calibration.txt`.

## Updates keep it

The correction isn't part of the firmware image. It is in the last 16 bytes of the flash, at `0x08007FF0`: the text `STICKCAL`, then 8 bytes for left, right, up and down of the left stick and of the right stick. 128 is no change and 141 is 10 % more.

- An update only erases the pages it writes, and the image ends before this one. So the correction stays, also with the official updater.
- `python flash.py calibration` writes only these last 512 bytes. The firmware stays as it is.
- If the dongle has no correction when you run `python flash.py`, the one in `calibration.txt` is added.
- `restore` with a backup that has a correction puts that one back.

> **Status:** measuring and correcting worked with one real dongle and controller, on an original Xbox. Updates with `flash.py` kept the correction on the same dongle. The official updater was only tested in an emulator.
