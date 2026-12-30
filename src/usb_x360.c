/* SPDX-License-Identifier: GPL-3.0-only */
/* Wired Xbox 360 controller for a PC, USB mode 2. An Xbox 360 console doesn't accept
 * it: that needs a security chip, which the dongle doesn't have.
 */
#include "usb.h"

/* ------------------------------------------------------------ descriptors */

/* The ID of Microsoft's wired controller, so Windows uses its driver for that one. */
static const struct usb_device_desc device_desc = {
    .length = sizeof device_desc,
    .type = DESC_DEVICE,
    .usb_version = 0x0110,
    .class = CLASS_VENDOR,
    .subclass = 0xFF,
    .protocol = 0xFF,
    .packet_size = 64,
    .vendor = 0x045E,
    .product = 0x028E,
    .version = 0x0110,
    .manufacturer_string = USB_STR_MANUFACTURER,
    .product_string = USB_STR_PRODUCT,
    .serial_string = USB_STR_SERIAL,
    .configurations = 1,
};

enum { INPUT_REPORT_LEN = 20 };
enum { SUBCLASS_X360 = 0x5D, PROTOCOL_X360_GAMEPAD = 0x01 };
/* clang-format off */
static const u8 config_desc[] = {
    USB_CONFIG_DESC(48, 500),
    USB_INTERFACE_DESC(2, CLASS_VENDOR, SUBCLASS_X360, PROTOCOL_X360_GAMEPAD),
    /* Microsoft's own descriptor. It is not documented; only the endpoints and the length of the
     * input report are recognisable. */
    16, 0x21, 0x10, 0x01, 0x01, 0x24,
        EP_IN, INPUT_REPORT_LEN, 0x03, 0x00, 0x03, 0x13,
        EP_OUT, 0x00, 0x03, 0x00,
    USB_INTERRUPT_ENDPOINT_DESC(EP_IN, 32, 8),
    USB_INTERRUPT_ENDPOINT_DESC(EP_OUT, 32, 8),
};
/* clang-format on */
_Static_assert(sizeof config_desc == 48, "total length");

/* clang-format off */
/* Which bits of the input report are used: 1 = yes. The layout is that of the report itself. */
static const u8 input_bits[INPUT_REPORT_LEN] = {
    0x00, INPUT_REPORT_LEN,                             /* report ID, length */
    0xFF,                                               /* d-pad, Start, Back, sticks pressed */
    0xF7,                                               /* LB, RB, Guide, unused, A, B, X, Y */
    0xFF, 0xFF,                                         /* left and right trigger */
    LE16(0xFFC0), LE16(0xFFC0),                         /* left stick X, Y: the highest 10 bits */
    LE16(0xFFC0), LE16(0xFFC0),                         /* right stick X, Y */
    0, 0, 0, 0, 0, 0,                                   /* unused */
};
/* clang-format on */

USB_STRING(manufacturer, USB_MANUFACTURER);
USB_STRING(product, "Hunter Xbox dongle (360 mode)");
USB_STRING(string5, "10F36D6");

/* clang-format off */
const struct usb_descriptors x360_descriptors = {
    .device = USB_DATA(device_desc),
    .config = USB_DATA(config_desc),
    .string = {
        [USB_STR_LANGUAGE] = USB_LANGUAGE,
        [USB_STR_MANUFACTURER] = USB_STRING_DATA(manufacturer),
        [USB_STR_PRODUCT] = USB_STRING_DATA(product),
        [USB_STR_SERIAL] = USB_SERIAL,
        [USB_STR_4] = USB_DATA(config_desc), /* not a string */
        [USB_STR_5] = USB_STRING_DATA(string5),
    },
};
/* clang-format on */

/* ------------------------------------------------------------ reports */

/* A real controller starts with these before its first input report. */
static const u8 k_intro[4][3] = {
    /* message, length, value */
    {0x01, 3, 0x0E},
    {0x02, 3, 0x00},
    {0x03, 3, 0x03},
    {0x08, 3, 0x00},
};
static u8 g_x360_intro; /* how many have been sent */

static void restart_intro(void) {
  g_x360_intro = 0;
}

struct input_report {
  u8               id, length;
  u8               buttons;  /* see xinput_buttons */
  u8               buttons2; /* B2_* */
  u8               trigger_l, trigger_r;
  struct xbox_axis left_x, left_y, right_x, right_y;
  u8               unused[6];
};
_Static_assert(sizeof(struct input_report) == INPUT_REPORT_LEN, "report length");
enum { B2_LB = 0x01, B2_RB = 0x02, B2_GUIDE = 0x04, B2_A = 0x10, B2_B = 0x20, B2_X = 0x40, B2_Y = 0x80 };

static struct xbox_axis axis(u8 stick) {
  return (struct xbox_axis){.low = 0, .high = stick_to_signed(stick)};
}

static u8 buttons2(void) {
  u8 buttons = 0;
  if (g_pad.misc & BTN_LB) {
    buttons |= B2_LB;
  }
  if (g_pad.misc & BTN_RB) {
    buttons |= B2_RB;
  }
  if (g_pad.extra & BTN_GUIDE) {
    buttons |= B2_GUIDE;
  }
  if (g_pad.extra & 0x02) {
    buttons |= B2_LB;
  }
  if (g_pad.extra & 0x04) {
    buttons |= B2_RB;
  }
  if (g_pad.face & BTN_A) {
    buttons |= B2_A;
  }
  if (g_pad.face & BTN_B) {
    buttons |= B2_B;
  }
  if (g_pad.face & BTN_X) {
    buttons |= B2_X;
  }
  if (g_pad.face & BTN_Y) {
    buttons |= B2_Y;
  }
  return buttons;
}

static void fill_input_report(struct input_report* report) {
  report->id = 0;
  report->length = INPUT_REPORT_LEN;
  report->buttons = xinput_buttons();
  report->buttons2 = buttons2();
  report->trigger_l = g_pad.trigger_l;
  report->trigger_r = g_pad.trigger_r;
  report->left_x = axis(g_pad.left_x);
  report->left_y = axis(~g_pad.left_y); /* up is positive */
  report->right_x = axis(g_pad.right_x);
  report->right_y = axis(~g_pad.right_y);
  for (int i = 0; i < 6; i++) {
    report->unused[i] = 0;
  }
}

static void x360_send_report(u8* buf) {
  if (g_x360_intro < 4) {
    for (int i = 0; i < 3; i++) {
      buf[i] = k_intro[g_x360_intro][i];
    }
    g_x360_intro++;
    usb_ep_transmit(&g_usb_dev, EP_IN, buf, 3);
    return;
  }
  fill_input_report((struct input_report*)buf);
  usb_ep_transmit(&g_usb_dev, EP_IN, buf, INPUT_REPORT_LEN);
}

static void x360_output_report(const u8* data, u32 len) {
  (void)len;
  if (data[0] == 0 && data[1] == 8) { /* rumble */
    g_rumble_big = data[3];
    g_rumble_small = data[4] > 0x18;
  }
}

/* ------------------------------------------------------------ requests */

static void x360_init(struct usb_dev* dev) {
  usbd_open_reports(dev, INPUT_REPORT_LEN, 1);
}

static void vendor_request(struct usb_dev* dev, const struct usb_setup* req) {
  enum {
    FROM_DEVICE = USB_FROM_DEVICE | USB_TYPE_VENDOR | USB_FOR_DEVICE,
    FROM_INTERFACE = USB_FROM_DEVICE | USB_TYPE_VENDOR | USB_FOR_INTERFACE,
    TO_INTERFACE = USB_TYPE_VENDOR | USB_FOR_INTERFACE
  };
  switch (req->bmRequestType) {
    case FROM_DEVICE:
      if (req->bRequest == 0x01) {
        usbd_ctl_send_data(dev, g_dongle_id, sizeof g_dongle_id); /* serial number */
      }
      break;
    case FROM_INTERFACE:
      if (req->bRequest == 0x01 && req->wValue >> 8 == 1) {
        usbd_ctl_send_data(dev, input_bits, sizeof input_bits);
        restart_intro();
        break;
      }
      /* fall through */
    case TO_INTERFACE:
      if (req->bRequest >= 0x81) {
        usbd_ctl_error(dev); /* the console's security check */
      }
      break;
  }
}

static void x360_setup(struct usb_dev* dev, const struct usb_setup* req) {
  if (usbd_interface_request(dev, req)) {
    return;
  }
  switch (req->bmRequestType & USB_TYPE_MASK) {
    case USB_TYPE_CLASS:
      usbd_ctl_error(dev);
      break;
    case USB_TYPE_VENDOR:
      vendor_request(dev, req);
      break;
  }
}

const struct usb_class x360_class = {
    .init = x360_init,
    .deinit = usbd_close_reports,
    .setup = x360_setup,
    .send_report = x360_send_report,
    .output_report = x360_output_report,
    .device_desc_read = restart_intro,
};
