/* SPDX-License-Identifier: GPL-3.0-only */
/* Correction for sticks that stop short of the edge (the idea is hunterfix's).
 *
 * It is in the last 16 bytes of the flash (ld/hunter.ld), outside the firmware
 * image: the text STICKCAL and then the 8 values. calibrate.py finds them and
 * flash.py writes them. Without them, the sticks go through as received.
 */
#include "hunter.h"

enum { NO_CORRECTION = 128, MAX_CORRECTION = 192 };

extern const struct {
  u8 mark[8], scale[8];
} _stick_cal; /* from ld/hunter.ld */
static const u8 k_mark[8] = {'S', 'T', 'I', 'C', 'K', 'C', 'A', 'L'};

struct stick_cal g_stick_cal = {sizeof g_stick_cal, 3, {0}}; /* 3 = string descriptor */

void stick_cal_off(void) {
  for (int i = 0; i < 8; i++) {
    g_stick_cal.scale[i] = NO_CORRECTION;
  }
}

void stick_cal_load(void) {
  stick_cal_off();
  for (int i = 0; i < 8; i++) {
    u8 scale = _stick_cal.scale[i];
    if (_stick_cal.mark[i] != k_mark[i] || scale < NO_CORRECTION || scale > MAX_CORRECTION) {
      return;
    }
  }
  for (int i = 0; i < 8; i++) {
    g_stick_cal.scale[i] = _stick_cal.scale[i];
  }
}
