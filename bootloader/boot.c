/* SPDX-License-Identifier: GPL-3.0-only */
/* The bootloader: it starts the firmware, or in update mode takes a new one over USB.
 *
 * It understands the packets of the official bootloader, so flash.py works with both. A packet
 * and its answer are 64 bytes: command, sum of the bytes after it, the rest.
 *
 *   D0            who are you? -> version 0x10, then "OPEN" and a version of our own
 *   B0 AA 55      start, size: erases the pages of this area
 *   A0 number     60 bytes; 9 packets are a page. Written and compared after the ninth
 *   E0 number     address, words (big-endian): reads
 *   C0            leaves update mode
 *
 * B0 refuses the bootloader's own area, A0 may be repeated if its answer got lost, E0 reads only
 * the flash, and damaged firmware is not started.
 */
#include "boot.h"

enum { HELLO = 0xD0, ERASE = 0xB0, WRITE = 0xA0, READ = 0xE0, FINISH = 0xC0 };
enum { OK = 0x5A, FAILED = 0x00, UNKNOWN = 0xFF };
enum { DATA_PER_PACKET = 60, WORDS_PER_PACKET = 15 };

static _Noreturn __attribute__((noinline)) void boot(void); /* not in page 0 */

/* ------------------------------------------------------------ page 0
 * The installer writes this page first, then the others. If it is interrupted there, this page
 * starts it again. So nothing here may use the other pages before BOOT_COMPLETE was seen. */

extern u32       _bss_start[], _stack_top[];
extern const u32 _bss_end[];

__attribute__((section(".page0"), naked)) void start_program(u32 at) {
  __asm volatile("ldr r1, [%0, #0]\n ldr r2, [%0, #4]\n msr msp, r1\n bx r2" ::"l"(at) : "r1", "r2");
}

__attribute__((section(".page0"), noreturn)) void Reset_Handler(void) {
  if (FLASH_WORD(BOOT_MARK) == BOOT_COMPLETE) {
    boot();
  }
  start_program(FLASH_BASE + APP);
}

__attribute__((section(".page0"))) static void Default_Handler(void) {
  SYSTEM_RESET();
  for (;;) {
  }
}

typedef void (*vector_t)(void);
/* No interrupts are used. */
__attribute__((section(".vectors"), used)) const vector_t vectors[4] = {(vector_t)_stack_top, Reset_Handler, Default_Handler, Default_Handler};
__attribute__((section(".name"), used)) const u32         g_name[3] = {BOOT_NAME_1, BOOT_NAME_2, 1 /* of page 0 */};
__attribute__((section(".mark"), used)) const u32         g_mark[2] = {BOOT_VERSION, BOOT_COMPLETE};

/* ------------------------------------------------------------ update mode */

static _Alignas(4) u8 g_packet[PACKET_SIZE], g_answer[PACKET_SIZE];
static u32 g_page[PAGE_SIZE / 4];
static u32 g_start, g_end;     /* the area of the last ERASE */
static u32 g_at, g_filled;     /* the page that is being received */
static u32 g_number, g_result; /* of the last WRITE */
static u8  g_leave;

static u32 little_endian(const u8* bytes) {
  return bytes[0] | bytes[1] << 8 | bytes[2] << 16 | (u32)bytes[3] << 24;
}
static u32 big_endian(const u8* bytes) {
  return (u32)bytes[0] << 24 | bytes[1] << 16 | bytes[2] << 8 | bytes[3];
}

static u32 erase(void) {
  u32 start = little_endian(&g_packet[4]), size = little_endian(&g_packet[8]);
  g_start = g_end = g_at = g_filled = 0;
  g_number = 0xFFFFFFFFu; /* so that WRITE has to begin with 0 */
  if (g_packet[2] != 0xAA || g_packet[3] != 0x55) {
    return FAILED;
  }
  if (start < APP || start > FLASH_SIZE || start % PAGE_SIZE || size > FLASH_SIZE - start) {
    return FAILED;
  }
  for (u32 at = start; at < start + size; at += PAGE_SIZE) {
    flash_erase_page(at);
  }
  for (u32 at = start; at < start + size; at += 4) {
    if (FLASH_WORD(at) != 0xFFFFFFFFu) {
      return FAILED;
    }
  }
  g_start = g_at = start;
  g_end = start + size;
  return OK;
}

static u32 write(void) {
  u32 number = g_packet[2] | g_packet[3] << 8;
  if (number == g_number) {
    return g_result; /* once more */
  }
  if (number == 0) {
    g_at = g_start;
    g_filled = 0;
  } else if (number != g_number + 1) {
    return FAILED;
  }
  if (g_at >= g_end) {
    return FAILED;
  }
  g_number = number;
  g_result = OK;
  u8* page = (u8*)g_page;
  for (u32 i = 0; i < DATA_PER_PACKET && g_filled < PAGE_SIZE; i++) {
    page[g_filled++] = g_packet[4 + i];
  }
  if (g_filled == PAGE_SIZE) {
    flash_write(g_at, g_page, PAGE_SIZE / 4);
    if (!flash_same(g_at, g_page, PAGE_SIZE / 4)) {
      g_result = FAILED;
    }
    g_at += PAGE_SIZE;
    g_filled = 0;
  }
  return g_result;
}

static void read(void) {
  u32 at = big_endian(&g_packet[4]) - FLASH_BASE, words = big_endian(&g_packet[8]);
  if (words > WORDS_PER_PACKET) {
    words = WORDS_PER_PACKET;
  }
  if (at % 4 || at > FLASH_SIZE || words * 4 > FLASH_SIZE - at) {
    words = 0;
  }
  for (u32 i = 0; i < words * 4; i++) { /* the highest byte of each word first */
    g_answer[4 + i] = FLASH_WORD(at + (i & ~3u)) >> (24 - 8 * (i & 3));
  }
}

static void handle_packet(void) {
  u32 sum = 0;
  for (u32 i = 2; i < PACKET_SIZE; i++) {
    sum += g_packet[i];
  }
  for (u32 i = 0; i < PACKET_SIZE; i++) {
    g_answer[i] = i < 4 ? g_packet[i] : 0;
  }

  if ((u8)sum != g_packet[1]) {
    g_answer[4] = FAILED;
  } else {
    switch (g_packet[0]) {
      case HELLO:
        g_answer[4] = 0x10;
        g_answer[5] = 'O';
        g_answer[6] = 'P';
        g_answer[7] = 'E';
        g_answer[8] = 'N';
        g_answer[9] = BOOT_VERSION;
        break;
      case ERASE:
        g_answer[4] = erase();
        break;
      case WRITE:
        g_answer[4] = write();
        break;
      case READ:
        read();
        break;
      case FINISH:
        g_answer[4] = OK;
        g_leave = 1;
        break;
      default:
        g_answer[4] = UNKNOWN;
        break;
    }
  }
  g_answer[1] = g_answer[2] + g_answer[3] + g_answer[4];
}

static _Noreturn void update_mode(void) {
  usb_start();
  while (!g_leave) {
    usb_poll();
    if (usb_receive(g_packet)) {
      handle_packet();
      usb_send(g_answer);
    }
  }
  for (u32 ms = 0; ms < 100 && !usb_sent(); ms++) { /* let the answer go out */
    usb_poll();
    delay(DELAY_MS(1));
  }
  request_update(0);
  usb_stop();
  chip_reset();
}

/* ------------------------------------------------------------ start */

/* The second way into update mode: pin 1.3 connected to GND while the dongle is plugged in. */
enum { PIN_NUMBER = 1 * 8 + 3, PIN = 1 << PIN_NUMBER };

static u32 pin_is_low(void) {
  PIN_IS_INPUT = PIN;
  PIN_CONFIG[PIN_NUMBER] = (PIN_CONFIG[PIN_NUMBER] & ~PIN_PULL_MASK) | PULL_UP << PIN_PULL_SHIFT;
  delay(10000);
  u32 low = !(GPIO_IN & PIN);
  PIN_CONFIG[PIN_NUMBER] &= ~PIN_PULL_MASK;
  return low;
}

static u32 crc32(u32 at, u32 end, u32 skip) /* without the word at skip */
{
  static const u32 k_table[16] = {
      /* the CRC of each value of 4 bits */
      0x00000000, 0x1DB71064, 0x3B6E20C8, 0x26D930AC, 0x76DC4190, 0x6B6B51F4, 0x4DB26158, 0x5005713C,
      0xEDB88320, 0xF00F9344, 0xD6D6A3E8, 0xCB61B38C, 0x9B64C2B0, 0x86D3D2D4, 0xA00AE278, 0xBDBDF21C,
  };
  u32 crc = 0xFFFFFFFFu;
  for (; at < end; at++) {
    if (at == skip) {
      at += 4;
    }
    crc ^= REG8(FLASH_BASE + at);
    crc = crc >> 4 ^ k_table[crc & 15];
    crc = crc >> 4 ^ k_table[crc & 15];
  }
  return ~crc;
}

static u32 firmware_valid(void) {
  u32 stack = FLASH_WORD(APP), start = FLASH_WORD(APP + 4) - FLASH_BASE, size = FLASH_WORD(APP_LENGTH);
  if (stack <= 0x20000000 || stack > 0x20002000 || !(start & 1) || start < APP || start >= FLASH_SIZE) {
    return 0;
  }
  if (FLASH_WORD(APP_NAME) != APP_NAME_1 || FLASH_WORD(APP_NAME + 4) != APP_NAME_2) {
    return 1;
  }
  if (size < 0x20 || size > FLASH_SIZE - APP) {
    return 0;
  }
  for (u32 tries = 0; tries < 3; tries++) { /* in case it was only read wrong */
    if (crc32(APP, APP + size, APP_CRC) == FLASH_WORD(APP_CRC)) {
      return 1;
    }
  }
  return 0;
}

static void boot(void) {
  for (u32* word = _bss_start; word < _bss_end; word++) {
    *word = 0;
  }
  clock_init();
  if (pin_is_low() || update_requested() || !firmware_valid()) {
    update_mode();
  }
  clock_restore();
  start_program(FLASH_BASE + APP);
}
