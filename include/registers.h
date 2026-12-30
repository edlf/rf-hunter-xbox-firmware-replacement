/* SPDX-License-Identifier: GPL-3.0-only */
/* The registers of the microcontroller, for the firmware and the bootloader. Those of the USB
 * block are in usb_registers.h.
 *
 * There is no data sheet for this chip. The names say what the official firmware and bootloader
 * use a register for; UNKNOWN_* are written as they do it, without knowing why.
 */
#ifndef REGISTERS_H
#define REGISTERS_H

#define REG32(address) (*(volatile u32*)(address))
#define REG8(address) (*(volatile u8*)(address))

/* ---- clocks and resets ----
 * One bit per part of the chip: writing 1 switches it, 0 leaves it as it is. */
#define PART_RESET_OFF REG32(0x40000004)
#define PART_RESET_ON REG32(0x40000008)
#define PART_CLOCK_ON REG32(0x40000014)
#define PART_CLOCK_OFF REG32(0x40000018)
enum { PART_TIMER = 0x400, PART_USB = 0x80000, PART_USB_PHY = 0x100000, PARTS_AT_START = 0x44 /* unknown which */ };

#define PLL_CTRL REG32(0x40000030)
#define PLL_LOCKED REG32(0x40000034) /* 1 = ready */
#define MAIN_CLOCK REG32(0x40000050)
#define MAIN_CLOCK_UPDATE REG32(0x40000054) /* 0 and then 1: MAIN_CLOCK becomes valid */
#define BUS_CLOCK_DIVIDER REG32(0x40000080)
#define PLL_ON 0x80000004u
enum { CLOCK_AT_START = 0, CLOCK_PLL = 1 }; /* MAIN_CLOCK */

#define VECTOR_TABLE REG32(0x40000024) /* where the interrupts find it: key, offset in the flash */
#define VECTOR_TABLE_KEY 0x55550000u

#define UNKNOWN_28 REG32(0x40000028) /* its low byte goes into the USB PHY */
#define UNKNOWN_C0 REG32(0x400000C0)
#define UNKNOWN_130 REG32(0x40000130)

/* ---- flash ---- */
#define FLASH_ERASE_GATE REG32(0x40000300) /* bit 8 has to be set while a page is erased */
#define FLASH_WAIT_STATES REG32(0x4000B000)
#define FLASH_KEY REG32(0x4000B004)  /* FLASH_KEY_1 and then _2: unlocks FLASH_CMD */
#define FLASH_PAGE REG32(0x4000B008) /* the page to erase */
#define FLASH_STATUS REG32(0x4000B00C)
#define FLASH_CMD REG32(0x4000B010)
#define FLASH_KEY_1 0x76543210u
#define FLASH_KEY_2 0xFEDCBA98u
enum { FLASH_GATE_OPEN = 0x100 };
enum { FLASH_BUSY = 0x10000, FLASH_STATUS_INFO = 0x10003 /* written before the information page is changed */ };
enum { FLASH_WRITE = 0x01, FLASH_ERASE = 0x02, FLASH_INFO = 0x08 /* in the information page */, FLASH_START = 0x10000 };
#define FLASH_LOCKED 0x80000000u /* in FLASH_CMD */

#define INFO_PAGE ((volatile u32*)0x1FFFF400)      /* outside the 32 KB; its first word is the request for update mode */
#define CHIP_UID ((const volatile u32*)0x4000B038) /* 4 words, different in every chip */

/* ---- pins ----
 * One bit per pin, for ports 0 to 3: port * 8 + pin. */
#define PIN_CONFIG ((volatile u32*)0x40001000) /* one word per pin */
#define GPIO_IN REG32(0x40020000)
#define GPIO_SET REG32(0x40020004)
#define GPIO_CLR REG32(0x40020008)
#define PIN_IS_OUTPUT REG32(0x40028004)
#define PIN_IS_INPUT REG32(0x40028008)
enum { PIN_FUNCTION_MASK = 0x07, PIN_PULL_SHIFT = 3, PIN_PULL_MASK = 0x18, PIN_CONFIG_80 = 0x80 /* unknown */ };

/* ---- timer ----
 * Four channels, of which the firmware uses the third. */
#define TIMER_FLAGS REG32(0x40009000)
#define TIMER_IRQ REG32(0x40009010)
#define TIMER_MODE REG32(0x40009020)
#define TIMER_PRESCALER REG32(0x40009070)
#define TIMER_CTRL REG32(0x40009090)
#define TIMER_PERIOD_3 REG32(0x400090C0)
#define TIMER_OUTPUT REG32(0x40009130)
#define TIMER_180 REG32(0x40009180) /* unknown */
enum { TIMER_FLAG_3 = 0x04, TIMER_RUN_3 = 0x40 };

/* ---- the processor itself (Arm's documentation of the Cortex-M0) ---- */
#define NVIC_ENABLE REG32(0xE000E100) /* one bit per interrupt */
#define NVIC_DISABLE REG32(0xE000E180)
#define NVIC_SET_PENDING REG32(0xE000E200)
#define NVIC_CLEAR_PENDING REG32(0xE000E280)
#define NVIC_PRIORITY ((volatile u32*)0xE000E400) /* one byte per interrupt, the top 2 bits count */
#define SYSTEM_RESET() (REG32(0xE000ED0C) = 0x05FA0004u)

#endif
