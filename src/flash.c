/* SPDX-License-Identifier: GPL-3.0-only */
/* Writing the flash. The chip stops the program meanwhile, so the code may be in the flash
 * itself, only not in a page that it erases. */
#include "flash.h"

#define UPDATE_REQUEST 0x5A55AA5Au
/* INFO_PAGE: word 0 is the request. Words 2 and 3 are not ours. */

static void wait(void) {
  while (FLASH_STATUS & FLASH_BUSY) {
  }
}

static void unlock(void) {
  if (!(FLASH_CMD & FLASH_LOCKED)) {
    return;
  }
  FLASH_KEY = FLASH_KEY_1;
  FLASH_KEY = FLASH_KEY_2;
}

static void lock(void) {
  FLASH_CMD |= FLASH_LOCKED;
}

void flash_erase_page(u32 at) {
  unlock();
  FLASH_ERASE_GATE |= FLASH_GATE_OPEN;
  wait();
  FLASH_PAGE = at / PAGE_SIZE;
  FLASH_CMD = FLASH_START | FLASH_ERASE;
  wait();
  FLASH_CMD &= ~FLASH_ERASE;
  FLASH_ERASE_GATE &= ~FLASH_GATE_OPEN;
  lock();
}

void flash_write(u32 at, const u32* words, u32 count) {
  unlock();
  FLASH_CMD = FLASH_WRITE;
  for (u32 i = 0; i < count; i++) {
    wait();
    REG32(at + 4 * i) = words[i];
  }
  wait();
  FLASH_CMD &= ~FLASH_WRITE;
  lock();
}

u32 flash_same(u32 at, const u32* words, u32 count) {
  for (u32 i = 0; i < count; i++) {
    if (FLASH_WORD(at + 4 * i) != words[i]) {
      return 0;
    }
  }
  return 1;
}

/* ------------------------------------------------------------ the request for update mode */

static void write_info(u32 word, u32 value) {
  FLASH_CMD = FLASH_INFO | FLASH_WRITE;
  wait();
  INFO_PAGE[word] = value;
  wait();
  FLASH_CMD = 0;
}

u32 update_requested(void) {
  return INFO_PAGE[0] == UPDATE_REQUEST;
}

void request_update(u32 on) {
  if (update_requested() == on) {
    return;
  }
  u32 word2 = INFO_PAGE[2], word3 = INFO_PAGE[3];
  unlock();
  FLASH_STATUS |= FLASH_STATUS_INFO;
  wait();
  FLASH_PAGE = 0;
  FLASH_CMD = FLASH_START | FLASH_INFO | FLASH_ERASE;
  wait();
  FLASH_CMD = 0;
  if (on) {
    write_info(0, UPDATE_REQUEST);
  }
  write_info(2, word2);
  write_info(3, word3);
  lock();
}
