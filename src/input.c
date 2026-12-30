/* SPDX-License-Identifier: GPL-3.0-only */
/* Radio packet -> buttons, sticks and triggers as the USB reports send them. */
#include "hunter.h"
#include "radio_packets.h"

struct controller g_received, g_pad;
u8                g_rumble_big, g_rumble_small;

/* ------------------------------------------------------------ sticks */

/* From newlib. The square root is the one without errno: its argument is never negative. */
float sinf(float angle);
float __ieee754_sqrtf(float value);

/* How much further the diagonals go: see scale_stick. */
#define CORNER_COEFF 0.30f
#define PI 3.14159265f

/* Distance of an axis byte from the centre (0..127). */
static u32 axis_distance_from_centre(u8 raw) {
  if (raw < STICK_CENTRE_Y) {
    return STICK_CENTRE_Y - raw;
  }
  if (raw > STICK_CENTRE_X) {
    return raw - STICK_CENTRE_X;
  }
  return 0;
}

/* A scaled distance back to an axis byte, on the same side of the centre as `raw`. */
static u8 distance_to_axis_byte(u8 raw, float distance) {
  if (raw == STICK_CENTRE_X || raw == STICK_CENTRE_Y) {
    return raw;
  }
  u32 steps = distance < 127.0f ? (u32)distance : 127; /* not past the edge */
  return (u8)(raw > STICK_CENTRE_X ? STICK_CENTRE_X + steps : STICK_CENTRE_Y - steps);
}

/* One stick: the main directions go through 1:1, the diagonals further.
 *   R = sqrt(dy^2 + dx^2)
 *   out = d * (sin(dx*pi/R) * sin(dy*pi/R) * CORNER_COEFF + 1)
 * With CORNER_COEFF=0, every value goes through as received. */
static void scale_stick(u8 raw_x, u8 raw_y, u32 dist_x, u32 dist_y, u8* out_x, u8* out_y) {
  float dx = (float)dist_x, dy = (float)dist_y;
  float radius = __ieee754_sqrtf(dy * dy + dx * dx); /* 0 in the centre: distance_to_axis_byte ignores corner_boost then */
  float corner_boost = sinf(dx * PI / radius) * sinf(dy * PI / radius) * CORNER_COEFF + 1.0f;
  *out_x = distance_to_axis_byte(raw_x, corner_boost * dx);
  *out_y = distance_to_axis_byte(raw_y, corner_boost * dy);
}

/* With the correction of src/stick_cal.c, never past the edge. */
static u32 stick_distance(u8 raw, const u8* scale) {
  /* scale[0] is for left/up (below the centre), scale[1] for right/down */
  u32 corrected = axis_distance_from_centre(raw) * scale[raw >> 7] >> 7;
  return corrected < 127 ? corrected : 127;
}

/* ------------------------------------------------------------ triggers */

/* Triggers rarely reach both ends of their range, so what is cut off at each end
 * grows by 1 with each full release (lo) and each full press (hi), up to 8 and then
 * from 0 again. The rest, [lo, 255 - hi], is stretched to [0, 255]. */
static struct trigger_range {
  u8 lo, release_armed, hi, press_armed;
} g_trigger_range[2];

static u8 trigger_stretch(u8 raw, struct trigger_range* range) {
  if (raw == 0) {
    if (range->release_armed) {
      range->release_armed = 0;
      if (++range->lo > 8) {
        range->lo = 0;
      }
    }
    range->press_armed = 1;
  } else {
    range->release_armed = 1;
    if (raw != 0xFF) {
      range->press_armed = 1;
    } else if (range->press_armed) {
      range->press_armed = 0;
      if (++range->hi > 8) {
        range->hi = 0;
      }
    }
  }
  u32 max = 0xFF - range->hi;
  if (raw < range->lo) {
    return 0;
  }
  if (raw > max) {
    return 0xFF;
  }
  return (u8)(((u32)raw - range->lo) * 0xFF / (max - range->lo));
}

/* ------------------------------------------------------------ from packet to report */

/* The USB interrupt can come at any point of this, so g_pad is only written at the end, with finished values. */
static void publish(void) {
  const struct controller* in = &g_received;
  const u8*                scale = g_stick_cal.scale;
  struct controller        out = *in;

  out.trigger_l = trigger_stretch(in->trigger_l, &g_trigger_range[0]);
  out.trigger_r = trigger_stretch(in->trigger_r, &g_trigger_range[1]);

  u32 lx = stick_distance(in->left_x, &scale[0]);
  u32 ly = stick_distance(in->left_y, &scale[2]);
  u32 rx = stick_distance(in->right_x, &scale[4]);
  u32 ry = stick_distance(in->right_y, &scale[6]);
  scale_stick(in->left_x, in->left_y, lx, ly, &out.left_x, &out.left_y);
  scale_stick(in->right_x, in->right_y, rx, ry, &out.right_x, &out.right_y);

  g_pad = out;
}

/* Pressure of A, B, X and Y: 0 stays 0, everything else 0x50 more. */
static u8 boost(u8 pressure) {
  if (pressure == 0) {
    return 0;
  }
  return pressure < 0xFF - 0x50 ? (u8)(pressure + 0x50) : 0xFF;
}

void input_packet_received(const struct controller_input* in) {
  u8                in1 = (u8)~in->dpad_and_misc, in2 = (u8)~in->face_and_shoulders; /* now 1 = pressed */
  struct controller state = {
      .extra = (u8)~in->extra,
      .left_x = in->left_x,
      .left_y = in->left_y,
      .right_x = in->right_x,
      .right_y = in->right_y,
      .trigger_l = in->trigger_l,
      .trigger_r = in->trigger_r,
      .black = in->pressure_black,
      .white = in->pressure_white,
      .a = boost(in->pressure_a),
      .b = boost(in->pressure_b),
      .x = boost(in->pressure_x),
      .y = boost(in->pressure_y),
  };
  if (in2 & IN2_LT) {
    state.misc |= BTN_LT;
  }
  if (in2 & IN2_RT) {
    state.misc |= BTN_RT;
  }
  if (in2 & IN2_LB) {
    state.misc |= BTN_LB;
  }
  if (in2 & IN2_RB) {
    state.misc |= BTN_RB;
  }
  if (in1 & IN1_BACK) {
    state.misc |= BTN_BACK;
  }
  if (in1 & IN1_LS) {
    state.misc |= BTN_LS;
  }
  if (in1 & IN1_RS) {
    state.misc |= BTN_RS;
  }
  if (in1 & IN1_START) {
    state.misc |= BTN_START;
  }

  if (in2 & IN2_Y) {
    state.face |= BTN_Y;
  }
  if (in2 & IN2_B) {
    state.face |= BTN_B;
  }
  if (in2 & IN2_A) {
    state.face |= BTN_A;
  }
  if (in2 & IN2_X) {
    state.face |= BTN_X;
  }

  if (in1 & IN1_UP) {
    state.dpad |= DPAD_UP;
  }
  if (in1 & IN1_RIGHT) {
    state.dpad |= DPAD_RIGHT;
  }
  if (in1 & IN1_DOWN) {
    state.dpad |= DPAD_DOWN;
  }
  if (in1 & IN1_LEFT) {
    state.dpad |= DPAD_LEFT;
  }

  g_received = state;
  publish();
}

/* At power-on, and while there is no controller. */
void inputs_set_neutral(void) {
  static const struct controller_input nothing_pressed = {
      .extra = 0xFF, /* the buttons: 0 = pressed */
      .dpad_and_misc = 0xFF,
      .face_and_shoulders = 0xFF,
      .left_x = STICK_CENTRE_X,
      .left_y = STICK_CENTRE_Y,
      .right_x = STICK_CENTRE_X,
      .right_y = STICK_CENTRE_Y,
  };
  input_packet_received(&nothing_pressed);
  g_rumble_big = g_rumble_small = 0;
}

/* ------------------------------------------------------------ for the reports */

u8 stick_to_signed(u8 raw) {
  return raw == STICK_CENTRE_X || raw == STICK_CENTRE_Y ? 0 : (u8)(raw + 0x80);
}

u8 xinput_buttons(void) {
  u8 buttons = g_pad.dpad & 0x0F;
  if (g_pad.misc & BTN_START) {
    buttons |= 0x10;
  }
  if (g_pad.misc & BTN_BACK) {
    buttons |= 0x20;
  }
  if (g_pad.misc & BTN_LS) {
    buttons |= 0x40;
  }
  if (g_pad.misc & BTN_RS) {
    buttons |= 0x80;
  }
  return buttons;
}
