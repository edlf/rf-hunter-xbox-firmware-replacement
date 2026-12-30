/* SPDX-License-Identifier: GPL-3.0-only */
/* What the dongle and the controller send each other. src/radio.c describes when. */
#ifndef RADIO_PACKETS_H
#define RADIO_PACKETS_H

#include "hunter.h"

/* Every packet starts with this, in both directions. */
struct packet_header {
  u8 dongle_id[3]; /* g_dongle_id[1..3] */
  u8 mark;         /* PACKET_MARK */
  u8 type;
};
enum { PACKET_MARK = 0x69 };
enum { PACKET_POLL = 0x01, PACKET_CONFIRM_ANSWER = 0x10, PACKET_CONFIRM = 0x11, PACKET_BEACON = 0x95 };

/* ---- looking for a controller ---- */
struct beacon {
  struct packet_header header;
  u8                   hop_lfsr[3]; /* from here on, both sides work out the same channels */
  u8                   id_sum;      /* of header.dongle_id */
};
struct beacon_answer {
  struct packet_header header;
  u8                   is_new[3]; /* all 0: the controller already knows this dongle */
  u8                   controller_id[4];
};

/* ---- telling it that it was heard ---- */
struct confirm {
  struct packet_header header;
  u8                   pattern[3]; /* CONFIRM_PATTERN */
  u8                   controller_id0;
  u8                   hop_lfsr_low;
};
struct confirm_answer {
  struct packet_header header;
  u8                   pattern[3];
  u8                   unknown;
};
enum { CONFIRM_PATTERN = 0x5A };

/* ---- connected ---- */
struct poll {
  struct packet_header header;
  u8                   zero;
  u8                   rumble_big, rumble_small;
  u8                   controller_id0;
  u8                   hop_lfsr_low; /* without bit 1 */
};
struct controller_input {
  struct packet_header header;
  u8                   extra;                            /* these three: 0 = pressed */
  u8                   dpad_and_misc;                    /* IN1_* */
  u8                   face_and_shoulders;               /* IN2_* */
  u8                   right_x, right_y, left_x, left_y; /* 0 = left/up, 0xFF = right/down */
  u8                   unknown1[4];
  u8                   pressure_y, pressure_b, pressure_a, pressure_x; /* 0 = released, 0xFF = fully pressed */
  u8                   pressure_white, pressure_black;
  u8                   trigger_l, trigger_r;
  u8                   unknown2;
};
enum { IN1_BACK = 0x01, IN1_LS = 0x02, IN1_RS = 0x04, IN1_START = 0x08, IN1_UP = 0x10, IN1_RIGHT = 0x20, IN1_DOWN = 0x40, IN1_LEFT = 0x80 };
enum { IN2_LT = 0x01, IN2_RT = 0x02, IN2_LB = 0x04, IN2_RB = 0x08, IN2_Y = 0x10, IN2_B = 0x20, IN2_A = 0x40, IN2_X = 0x80 };

union radio_packet {
  u8                      bytes[32];
  struct packet_header    header;
  struct beacon           beacon;
  struct beacon_answer    beacon_answer;
  struct confirm          confirm;
  struct confirm_answer   confirm_answer;
  struct poll             poll;
  struct controller_input input;
};
_Static_assert(sizeof(struct beacon) == 9 && sizeof(struct beacon_answer) == 12 && sizeof(struct confirm) == 10 && sizeof(struct confirm_answer) == 9 &&
                   sizeof(struct poll) == 10 && sizeof(struct controller_input) == 25,
               "the lengths of the packets");

void input_packet_received(const struct controller_input* in); /* src/input.c */

#endif
