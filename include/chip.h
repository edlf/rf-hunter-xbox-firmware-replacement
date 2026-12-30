/* SPDX-License-Identifier: GPL-3.0-only */
/* The microcontroller: its registers, and the helpers of src/chip.c. */
#ifndef CHIP_H
#define CHIP_H

#include "hunter.h"
#include "registers.h"

/* ---- clocks ---- */
void clock_init(void);                /* 96 MHz from the PLL (src/clock.c) */
void clock_enable(u32 parts, u32 on); /* PART_* */
void clock_reset(u32 parts, u32 on);  /* holds them in reset, or releases them */

/* ---- pins ---- */
enum { GPIO_INPUT = 8, GPIO_OUTPUT = 9 };
enum { PULL_NONE = 0, PULL_UP = 2 };
void gpio_init(u32 port, u32 pin, u32 mode, u32 pull); /* an output starts high */
u32  gpio_read_pin(u32 port, u32 pin);

/* ---- interrupts ---- */
enum { IRQ_TICK = 4, IRQ_USB_CLOCK = 11, IRQ_USB = 13 };
void irq_enable(u32 irq, u32 priority); /* priority 0 (first) to 3 */
void IRQ4_Handler(void);                /* src/chip.c */
void IRQ11_Handler(void);               /* src/usb_drv.c */
void IRQ13_Handler(void);               /* src/usb_drv.c */

/* ---- the 8 ms radio tick ---- */
void tick_timer_start(void);

#endif
