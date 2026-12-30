# Changing the code

- **Keep the way into update mode working**: `mode_combo_check` in `src/usb_mode.c`, string `0xFF` in `src/usb_requests.c`, and `enter_bootloader_if_requested` in `src/system.c`. Without it, the dongle can't be flashed over USB again.
- **The firmware has to start.** The bootloader starts it through the vector table at `0x08001000`, which `ld/hunter.ld` puts first. An image that doesn't start can't switch to update mode either.
- There is room for 26,728 bytes of code and constants, and 2 KB of RAM. The build prints what is used and stops if something doesn't fit. The linker decides where everything goes.
- The last 512 bytes of the flash hold the [stick correction](calibration.md). The image must not reach them; `ld/hunter.ld` checks that.
- `delay()` in `src/delay.c` is a timing loop in assembly. The radio and the USB start need these waits, so don't shorten them without testing.
- The build uses `-fno-inline`, because the timing was tested that way.
