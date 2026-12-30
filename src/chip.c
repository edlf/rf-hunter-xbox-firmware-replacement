/* SPDX-License-Identifier: GPL-3.0-only */
/* The microcontroller's basics: peripheral clocks, GPIO, the interrupt controller
 * and the 8 ms timer behind the radio tick.
 */
#include "chip.h"

/* ------------------------------------------------------------ clocks */

void clock_enable(u32 parts, u32 on) {
  if (on) {
    PART_CLOCK_ON = parts;
  } else {
    PART_CLOCK_OFF = parts;
  }
}

void clock_reset(u32 parts, u32 on) {
  if (on) {
    PART_RESET_ON = parts;
  } else {
    PART_RESET_OFF = parts;
  }
}

/* ------------------------------------------------------------ pins */

void gpio_init(u32 port, u32 pin, u32 mode, u32 pull) {
  u32 pin_number = port * 8 + pin;
  u32 other_bits = PIN_CONFIG[pin_number] & ~(u32)(PIN_FUNCTION_MASK | PIN_PULL_MASK);
  if (mode == GPIO_OUTPUT) {
    PIN_IS_OUTPUT = 1u << pin_number;
  } else {
    PIN_IS_INPUT = 1u << pin_number;
  }
  PIN_CONFIG[pin_number] = other_bits | pull << PIN_PULL_SHIFT | PIN_CONFIG_80;
}

u32 gpio_read_pin(u32 port, u32 pin) {
  return GPIO_IN >> (port * 8 + pin) & 1;
}

/* ------------------------------------------------------------ interrupts */

void irq_enable(u32 irq, u32 priority) {
  volatile u32* reg = NVIC_PRIORITY + (irq >> 2);
  u32           shift = (irq & 3) * 8;
  *reg = (priority << 6) << shift | (*reg & ~(0xFFu << shift));
  NVIC_ENABLE = 1u << irq;
}

/* ------------------------------------------------------------ radio tick
 * The timer counts at 2 MHz: the 96 MHz bus clock / 48. */

void tick_timer_start(void) {
  clock_enable(PART_TIMER, 1);
  clock_reset(PART_TIMER, 1);
  clock_reset(PART_TIMER, 0);
  TIMER_PRESCALER = 48 - 1;
  TIMER_MODE &= ~0x300u;
  TIMER_PERIOD_3 = 8000 * 2 - 1; /* 8 ms */
  TIMER_OUTPUT &= ~0x300u;
  TIMER_CTRL = (TIMER_CTRL & ~0x180u) | 0x80;
  TIMER_180 &= ~0x30u;
  TIMER_CTRL |= TIMER_RUN_3;
  TIMER_IRQ |= TIMER_FLAG_3;
  irq_enable(IRQ_TICK, 2);
}

void IRQ4_Handler(void) {
  if ((TIMER_FLAGS & TIMER_FLAG_3) && (TIMER_CTRL & TIMER_RUN_3)) {
    TIMER_FLAGS = TIMER_FLAG_3; /* clears it */
    radio_tick();
  }
}
