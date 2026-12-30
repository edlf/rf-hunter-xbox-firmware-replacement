/* SPDX-License-Identifier: GPL-3.0-only */
/* The dongle starts as an original Xbox controller. An Xbox never asks for the product
 * string just before SET_CONFIGURATION, but PCs and others do: src/usb_requests.c
 * notices, and 0.4 s later the dongle becomes a PC gamepad.
 */
#include "usb.h"

static u8 g_seen, g_ticks;

void host_is_hid(void) {
  g_seen = 1;
}
void usb_host_detect_reset(void) {
  g_seen = 0;
}

/* Every radio tick (8 ms). */
void usb_host_detect_tick(void) {
  if (!g_seen) {
    g_ticks = 0;
  } else if (g_ticks < 50) {
    g_ticks++;
  } else {
    g_ticks = 0;
    g_seen = 0;
    usb_request_mode(USB_MODE_HID_SMALL);
  }
}
