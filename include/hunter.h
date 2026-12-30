/* SPDX-License-Identifier: GPL-3.0-only */
/* What all parts of the firmware share: types, delays, and the state of the
 * controller between the radio (which fills it in) and USB (which reports it).
 */
#ifndef HUNTER_H
#define HUNTER_H

#include <stdint.h>

typedef uint8_t  u8;
typedef uint16_t u16;
typedef uint32_t u32;

/* ---- delays (src/delay.c) ---- */
#define DELAY_US(us) ((us) * 16u)
#define DELAY_MS(ms) DELAY_US((ms) * 1000u)
void delay(u32 passes); /* delay(DELAY_US(100)) waits 100 us */

/* ---- the controller (src/input.c) ---- */
/* face, misc and extra. The other bits of extra are unknown. */
enum { BTN_X = 0x10, BTN_A = 0x20, BTN_B = 0x40, BTN_Y = 0x80 };
enum { BTN_LB = 0x01, BTN_RB = 0x02, BTN_LT = 0x04, BTN_RT = 0x08, BTN_BACK = 0x10, BTN_START = 0x20, BTN_LS = 0x40, BTN_RS = 0x80 };
enum { BTN_GUIDE = 0x01 }; /* the Home button */
/* dpad, and the sticks in the centre */
enum { DPAD_UP = 0x01, DPAD_DOWN = 0x02, DPAD_LEFT = 0x04, DPAD_RIGHT = 0x08 };
enum { STICK_CENTRE_X = 0x80, STICK_CENTRE_Y = 0x7F };

struct controller {
  _Alignas(4) u8 face;                 /* aligned, so that it is copied a word at a time */
  u8 misc, extra, dpad;                /* buttons: 1 = pressed */
  u8 left_x, left_y, right_x, right_y; /* sticks: 0 = left/up, 0xFF = right/down */
  u8 trigger_l, trigger_r;             /* these and the rest: 0 = released, 0xFF = fully pressed */
  u8 black, white, a, b, x, y;
};
extern struct controller g_received; /* from the last radio packet */
extern struct controller g_pad;      /* with corrected sticks and triggers: the USB reports are built from this */

/* Rumble strength from the host, sent to the controller with every poll. */
extern u8 g_rumble_big, g_rumble_small;

void inputs_set_neutral(void); /* nothing pressed, sticks centred */
u8   stick_to_signed(u8 raw);  /* 0..0xFF -> two's complement, 0 in the centre */
u8   xinput_buttons(void);     /* the d-pad, Start, Back and stick clicks as both Xbox reports have them */

/* ---- radio link to the controller (src/radio.c) ---- */
extern u8 g_dongle_id[4]; /* from the chip's unique ID; the radio uses bytes 1..3 */
void      radio_init(void);
void      radio_tick(void); /* every 8 ms, from the timer interrupt */

/* ---- updates ---- */
extern volatile u8 g_update_wanted; /* set to 1: the main loop restarts into update mode */

/* ---- stick calibration (src/stick_cal.c) ---- */
/* How much further each direction goes, in 1/128 (128 = as received). Left, right,
 * up, down of the left stick, then of the right one. It starts like a USB string
 * descriptor, so that it can be sent to the computer as one. */
extern struct stick_cal {
  u8 length, type, scale[8];
} g_stick_cal;
void stick_cal_load(void); /* from flash */
void stick_cal_off(void);  /* until the next load: for measuring */

#endif
