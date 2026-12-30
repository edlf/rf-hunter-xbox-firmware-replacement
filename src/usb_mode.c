/* SPDX-License-Identifier: GPL-3.0-only */
/* The USB mode: which device the dongle is, and what changes it.
 *
 *   src/host_detect.c   the host asks for something that an Xbox never asks for
 *   mode_combo_check    buttons held for 1 s
 *   usb_mode_command    a program on the computer
 *
 * They all run in interrupts and only say which mode it should be
 * (usb_request_mode). The main loop then does it.
 */
#include "usb.h"

u8                 g_usb_mode;
static volatile u8 g_pending_mode; /* 0 = none */
static u8          g_hold_mode;    /* the mode of the combo that is held, 0 = none */
static u8          g_hold_count;   /* radio ticks that it has been held, up to HOLD_TICKS */

static void usb_set_mode(u32 mode) {
  const struct usb_class*       cls;
  const struct usb_descriptors* desc;
  switch (mode) {
    case USB_MODE_HID:
      cls = &hid_class;
      desc = &hid_descriptors;
      break;
    case USB_MODE_X360:
      cls = &x360_class;
      desc = &x360_descriptors;
      break;
    case USB_MODE_XBOX:
      cls = &xbox_class;
      desc = &xbox_descriptors;
      break;
    case USB_MODE_HID_SMALL:
      cls = &hid_small_class;
      desc = &hid_small_descriptors;
      break;
    default:
      return;
  }
  g_usb_mode = mode;
  usbd_init(&g_usb_dev, desc, cls);
}

void usb_mode_init_default(void) {
  g_pending_mode = 0;
  usb_host_detect_reset();
  usb_set_mode(USB_MODE_XBOX);
}

void usb_apply_pending_mode(void) {
  if (!g_pending_mode) {
    return;
  }
  usb_disconnect();
  delay(DELAY_MS(4));
  usb_set_mode(g_pending_mode);
  g_pending_mode = 0;
}

void usb_request_mode(u32 mode) {
  if (mode == USB_MODE_XBOX) {
    usb_host_detect_reset();
  }
  g_pending_mode = mode;
}

/* The computer can ask for the PC gamepad, the same as with Home + A, and for the
 * mode after power-on. */
void usb_mode_command(u32 mode) {
  if (mode == USB_MODE_HID || mode == USB_MODE_XBOX) {
    usb_request_mode(mode);
  }
}

/* The combos: Home and one other button, and nothing else but the d-pad. Home isn't
 * on an original Xbox controller, so no game asks for it. Home alone does nothing. */
static u32 held_combo(void) {
  if ((g_received.extra & 0x0F) != BTN_GUIDE || g_received.misc != 0) {
    return 0;
  }
  switch (g_received.face) {
    case BTN_A:
      return USB_MODE_HID;
    case BTN_B:
      return USB_MODE_X360;
    case BTN_X:
      return USB_MODE_XBOX;
    default:
      return 0;
  }
}

/* Every radio tick (8 ms). Acts once, when a combo has been held for 1 s. */
void mode_combo_check(void) {
  enum { HOLD_TICKS = 126 };
  u32 mode = held_combo();
  if (mode != g_hold_mode) {
    g_hold_mode = mode;
    g_hold_count = 0;
  }
  if (!mode || g_hold_count == HOLD_TICKS || ++g_hold_count < HOLD_TICKS) {
    return;
  }
  if (mode == g_usb_mode) {
    return; /* no reconnect in the middle of a game */
  }

  usb_request_mode(mode);
}
