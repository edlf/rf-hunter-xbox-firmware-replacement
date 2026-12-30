/* SPDX-License-Identifier: GPL-3.0-only */
/* The main clock, for the firmware and the bootloader. */
#include "chip.h"
#include "usb_registers.h"

/* 96 MHz from the PLL. */
void clock_init(void) {
  UNKNOWN_130 = 0x8005;
  PART_CLOCK_ON = PARTS_AT_START;
  FLASH_WAIT_STATES = 3; /* the flash is slower than 96 MHz */
  BUS_CLOCK_DIVIDER = 1;
  UNKNOWN_C0 = 2;
  USB_CTRL &= ~USB_CTRL_AT_START;
  PLL_CTRL = PLL_ON;
  for (u32 i = 0; PLL_LOCKED != 1;) { /* at most 0x8001 reads */
    if (i++ >= 0x8000) {
      break;
    }
  }
  delay(8000); /* let it settle: 48000 cycles of the start-up clock */
  MAIN_CLOCK = CLOCK_PLL;
  MAIN_CLOCK_UPDATE = 0;
  MAIN_CLOCK_UPDATE = 1;
}
