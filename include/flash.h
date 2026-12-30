/* SPDX-License-Identifier: GPL-3.0-only */
/* Writing the flash, for the firmware and the bootloader (src/flash.c). */
#ifndef FLASH_H
#define FLASH_H

#include "chip.h"

/* The flash is at 0x08000000 and, until the firmware changes that, at 0 too. It is
 * read at the first address and written at the second. */
#define FLASH_BASE 0x08000000u
enum { FLASH_SIZE = 0x8000, PAGE_SIZE = 512 };
#define FLASH_WORD(at) REG32(FLASH_BASE + (at))

/* Only for the bootloader: `at` is an offset in the flash. */
void flash_erase_page(u32 at);
void flash_write(u32 at, const u32* words, u32 count);
u32  flash_same(u32 at, const u32* words, u32 count);

/* The request to stay in update mode, in the chip's information page. The firmware makes it
 * (src/system.c), and it stays until update mode is left. */
u32  update_requested(void);
void request_update(u32 on);

#endif
