/* SPDX-License-Identifier: GPL-3.0-only */
/* Replaces the bootloader. flash.py writes this in the place of the firmware, and the old
 * bootloader starts it. Afterwards the dongle is in update mode, ready for the firmware.
 *
 * If the power fails:
 *   before page 0 is erased     the old bootloader starts this again
 *   while page 0 is written     the dongle doesn't start any more, and needs an ST-Link.
 *                               This is one page, some hundredths of a second
 *   after that                  the new page 0 starts this again, and it continues
 */
#include "boot.h"

static const _Alignas(4) u8 k_new[BOOT_SIZE] = {
#embed "../build/bootloader.bin"
};
#define NEW ((const u32*)k_new)
enum { PAGE_WORDS = PAGE_SIZE / 4, PAGES = BOOT_SIZE / PAGE_SIZE };

/* The official bootloader: only this one is replaced. The sum of its words is an FNV-1a hash. */
#define OFFICIAL_SUM 0x74C5457Bu

/* In every page of it a bit that does nothing: in code that never runs. Clearing them shows
 * whether the chip lets us write there, before anything is erased. */
static const struct {
  u16 at, bit;
} k_spare[PAGES] = {
    {0x040, 0x01}, /* vector of interrupt 0 */
    {0x200, 0x01}, /* skips other settings of an interface: there are none */
    {0x554, 0x02}, /* hard fault: endless loop */
    {0x78C, 0x10}, /* PendSV */
    {0x850, 0x01}, /* SET_PROTOCOL */
    {0xB3C, 0x10}, /* SysTick */
    {0xD8C, 0x02}, /* after the firmware, which never returns */
    {0xE54, 0x01}, /* endless loop after a reset */
};

static u32 is_ours(void) {
  return FLASH_WORD(BOOT_NAME) == BOOT_NAME_1 && FLASH_WORD(BOOT_NAME + 4) == BOOT_NAME_2;
}

static u32 is_official(void) {
  u32 sum = 0x811C9DC5u;
  for (u32 at = 0; at < BOOT_SIZE; at += 4) {
    u32 word = FLASH_WORD(at);
    if (at == k_spare[at / PAGE_SIZE].at) {
      word |= k_spare[at / PAGE_SIZE].bit; /* we may have cleared it already */
    }
    sum = (sum ^ word) * 0x01000193u;
  }
  return sum == OFFICIAL_SUM;
}

static u32 writable(void) {
  for (u32 i = 0; i < PAGES; i++) {
    u32 at = k_spare[i].at, word = FLASH_WORD(at) & ~k_spare[i].bit;
    flash_write(at, &word, 1);
    if (FLASH_WORD(at) != word) {
      return 0;
    }
  }
  return 1;
}

static u32 done(u32 page) {
  return flash_same(page * PAGE_SIZE, NEW + page * PAGE_WORDS, PAGE_WORDS);
}

static void write_page(u32 page) {
  while (!done(page)) { /* there is no way back, so it tries until it works */
    flash_erase_page(page * PAGE_SIZE);
    flash_write(page * PAGE_SIZE, NEW + page * PAGE_WORDS, PAGE_WORDS);
  }
}

static void install(void) {
#ifdef TEST_ONLY /* bootloader-test.bin: only clears the unused bits, and flash.py looks which ones it got */
  if (is_official()) {
    for (u32 i = 0; i < PAGES; i++) {
      u32 word = FLASH_WORD(k_spare[i].at) & ~k_spare[i].bit;
      flash_write(k_spare[i].at, &word, 1);
    }
  }
  return;
#endif
  if (flash_same(0, NEW, BOOT_SIZE / 4)) {
    return;
  }

  /* While the mark in the last page is missing, our page 0 starts this again. So with a page 0
   * of ours that page goes first, and in any case it comes back last. */
  if (is_ours()) {
    flash_erase_page((PAGES - 1) * PAGE_SIZE);
  } else if (!(is_official() && writable())) {
    return; /* the old one stays */
  }
  write_page(0);
  flash_erase_page((PAGES - 1) * PAGE_SIZE);
  for (u32 page = 1; page < PAGES; page++) {
    write_page(page);
  }
}

extern u32 _stack_top[];

__attribute__((noreturn)) void Reset_Handler(void) {
  __asm volatile("cpsid i");
  clock_init();
  request_update(1); /* first: whichever bootloader is there afterwards, it stays in update mode */
  install();
  chip_reset();
}

typedef void (*vector_t)(void);
__attribute__((section(".vectors"), used)) const vector_t vectors[4] = {
    (vector_t)_stack_top,
    Reset_Handler,
    chip_reset,
    chip_reset,
};
