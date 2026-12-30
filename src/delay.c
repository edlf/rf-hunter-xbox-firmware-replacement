/* SPDX-License-Identifier: GPL-3.0-only */
/* The busy-wait behind every fixed delay: radio chip, PLL, USB. */
#include "hunter.h"

/* Waits `passes` (at least 1) x 6 cycles: 1/16 us each at 96 MHz, see DELAY_US.
 * In assembly because the compiler removes an empty C loop, and its length
 * would change with the compiler. Slow flash can only make it longer. */
void delay(u32 passes) {
  __asm volatile(
      ".syntax unified\n"
      "  .balign 4, 0xC0\n" /* (0xC0C0: a harmless instruction as filler) */
      "1: nop\n"
      "  nop\n"
      "  subs  %0, #1\n"
      "  bne   1b\n"
      : "+l"(passes)
      :
      : "cc");
}
