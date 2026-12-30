/* SPDX-License-Identifier: GPL-3.0-only */
/* Startup, the main loop and the way into update mode.
 *
 * Reset_Handler sets up the clocks and the RAM and calls main, which starts
 * everything and then only waits for a new USB mode or an update request. The
 * rest happens in interrupts: the radio tick (src/chip.c) and USB (src/usb_drv.c).
 */
#include "flash.h"
#include "usb.h"

volatile u8 g_update_wanted;

int  main(void);
void Reset_Handler(void);

/* ------------------------------------------------------------ startup, exceptions */

/* from ld/hunter.ld */
extern u32       _data_start[], _stack_top[];
extern const u32 _data_end[], _data_load[], _bss_end[];

__attribute__((noreturn)) void Reset_Handler(void) {
  __asm volatile("mov sp, %0" ::"l"(_stack_top)); /* the bootloader's stack could be anywhere */
  clock_init();
  const u32* from = _data_load;
  u32*       to = _data_start;
  while (to < _data_end) {
    *to++ = *from++;
  }
  while (to < _bss_end) {
    *to++ = 0;
  }
  main();
  for (;;) {
  }
}

static void Default_Handler(void) {
  for (;;) {
  }
}
static void Ignore_Handler(void) {}

typedef void (*vector_t)(void);
#define DEFAULT Default_Handler
#define IGNORE Ignore_Handler
/* clang-format off */
__attribute__((section(".vectors"), used)) const vector_t vectors[32] = {
    (vector_t)_stack_top, Reset_Handler, IGNORE /* NMI */, DEFAULT /* hard fault */,
    0, 0, 0, 0 /* build.py puts the checksum in these 4 */, 0, 0, 0, IGNORE /* SVC */, 0, 0, IGNORE /* PendSV */, IGNORE /* SysTick */,
    /* interrupts 0 to 15 */
    DEFAULT, DEFAULT, DEFAULT, DEFAULT, IRQ4_Handler, DEFAULT, DEFAULT, DEFAULT,
    DEFAULT, DEFAULT, DEFAULT, IRQ11_Handler, DEFAULT, IRQ13_Handler, DEFAULT, DEFAULT,
};
/* clang-format on */
#undef DEFAULT
#undef IGNORE

/* ------------------------------------------------------------ main */

/* If the host asked for update mode (src/usb_requests.c): leave the bus, tell the
 * bootloader to stay, and restart. */
static void enter_bootloader_if_requested(void) {
  if (!g_update_wanted) {
    return;
  }
  usb_soft_disconnect();
  delay(DELAY_MS(1));
  request_update(1);
  __asm volatile("dsb" ::: "memory");
  SYSTEM_RESET();
  __asm volatile("dsb" ::: "memory");
  for (;;) {
  }
}

/* Pins 2.3 and 2.4: outputs, high. */
static void board_gpio_init(void) {
  gpio_init(2, 4, GPIO_OUTPUT, PULL_NONE);
  gpio_init(2, 3, GPIO_OUTPUT, PULL_NONE);
  GPIO_SET = 1u << (2 * 8 + 3);
  GPIO_SET = 1u << (2 * 8 + 4);
}

static void app_init(void) {
  delay(DELAY_MS(7)); /* power settles */
  board_gpio_init();
  stick_cal_load();
  inputs_set_neutral();
  radio_init();
  usb_mode_init_default();
  tick_timer_start();
}

int main(void) {
  VECTOR_TABLE = VECTOR_TABLE_KEY | 0x1000; /* the firmware's own, not the bootloader's */
  delay(DELAY_MS(1));
  app_init();
  for (;;) {
    usb_apply_pending_mode();
    enter_bootloader_if_requested();
  }
}
