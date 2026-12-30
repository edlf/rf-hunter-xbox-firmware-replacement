/* SPDX-License-Identifier: GPL-3.0-only */
/* The way back to the first clock, and a reset. */
#include "boot.h"

void clock_restore(void) {
  MAIN_CLOCK = CLOCK_AT_START;
  MAIN_CLOCK_UPDATE = 0;
  MAIN_CLOCK_UPDATE = 1;
  BUS_CLOCK_DIVIDER = 1;
  FLASH_WAIT_STATES = 0;
}

void chip_reset(void) {
  __asm volatile("dsb" ::: "memory");
  SYSTEM_RESET();
  for (;;) {
  }
}
