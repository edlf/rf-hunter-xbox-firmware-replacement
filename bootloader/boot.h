/* SPDX-License-Identifier: GPL-3.0-only */
/* The bootloader and its installer. They use src/clock.c, src/flash.c and src/delay.c of
 * the firmware, and nothing else. */
#ifndef BOOT_H
#define BOOT_H

#include "../include/flash.h"

/* ---- where things are: offsets in the 32 KB flash ---- */
enum { BOOT_SIZE = 0x1000, APP = BOOT_SIZE };

/* ---- how to recognise this bootloader ----
 * Its name follows the vectors in page 0. Its last word is written last: without BOOT_COMPLETE
 * there, the bootloader is only half there, and page 0 starts the program at APP instead: the
 * installer, which then continues.
 * Page 0 is the same in every version, so an update of the bootloader never has to erase it: that
 * is the only moment in which a power cut would be the end. The version is in the last page. */
enum { BOOT_NAME = 0x10, BOOT_MARK = BOOT_SIZE - 4 };
#define BOOT_NAME_1 0x544E5548u /* "HUNT" */
#define BOOT_NAME_2 0x544F4F42u /* "BOOT" */
#define BOOT_COMPLETE 0x600D600Du

/* ---- the checksum of the firmware ----
 * In vectors that the processor doesn't have, at the start of the firmware: its name, its size, and
 * the CRC-32 of all of it but the CRC itself. build.py puts them there. Firmware without the name
 * is started without a check: the official one and older ones of ours. */
enum { APP_NAME = APP + 0x10, APP_LENGTH = APP + 0x18, APP_CRC = APP + 0x1C };
#define APP_NAME_1 0x544E5548u /* "HUNT" */
#define APP_NAME_2 0x31435243u /* "CRC1" */

/* ---- chip.c ---- */
void           clock_restore(void); /* back to the clock the chip starts with */
_Noreturn void chip_reset(void);
_Noreturn void start_program(u32 at); /* through its vector table */

/* ---- usb.c ---- */
enum { PACKET_SIZE = 64 };
void usb_start(void);
void usb_stop(void);
void usb_poll(void);          /* answers the computer's standard requests */
u32  usb_receive(u8* packet); /* 1: here is one */
void usb_send(const u8* packet);
u32  usb_sent(void); /* has the computer collected it? */

#endif
