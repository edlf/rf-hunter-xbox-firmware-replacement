/* SPDX-License-Identifier: GPL-3.0-only */
/* Gamepads for PCs: USB mode 1, with the PS3
 * controller's report, and mode 8 with a smaller one.
 */
#include "usb.h"

/* ------------------------------------------------------------ descriptors */

#define HID_DEVICE_DESC(id)                        \
  {                                                \
      .length = sizeof(struct usb_device_desc),    \
      .type = DESC_DEVICE,                         \
      .usb_version = 0x0110,                       \
      .packet_size = 64,                           \
      .vendor = 0x2563,                            \
      .product = (id),                             \
      .version = 0x0100,                           \
      .manufacturer_string = USB_STR_MANUFACTURER, \
      .product_string = USB_STR_PRODUCT,           \
      .serial_string = USB_STR_SERIAL,             \
      .configurations = 1,                         \
  }
static const struct usb_device_desc device_desc = HID_DEVICE_DESC(0x0068);
static const struct usb_device_desc device_desc_small = HID_DEVICE_DESC(0x0526);

/* clang-format off */
/* The PS3 controller's report. struct ps3_report has names for the bytes. */
static const u8 report_desc[] = {
    HID_USAGE_PAGE(PAGE_DESKTOP),
    HID_USAGE(USAGE_GAMEPAD),
    HID_COLLECTION(HID_APPLICATION),
        /* bytes 0 and 1: 13 buttons, 3 unused bits */
        HID_LOGICAL_MIN(0), HID_LOGICAL_MAX(1),
        HID_PHYSICAL_MIN(0), HID_PHYSICAL_MAX(1),
        HID_REPORT_SIZE(1), HID_REPORT_COUNT(13),
        HID_USAGE_PAGE(PAGE_BUTTON), HID_USAGE_MIN(1), HID_USAGE_MAX(13),
        HID_INPUT(HID_VARIABLE),
        HID_REPORT_COUNT(3), HID_INPUT(HID_CONSTANT),

        /* byte 2: the d-pad, 0 to 7 clockwise in steps of 45 degrees; 4 unused bits */
        HID_USAGE_PAGE(PAGE_DESKTOP),
        HID_LOGICAL_MAX(7), HID_PHYSICAL_MAX16(315),
        HID_REPORT_SIZE(4), HID_REPORT_COUNT(1),
        HID_UNIT(HID_UNIT_DEGREES), HID_USAGE(USAGE_HAT_SWITCH),
        HID_INPUT(HID_VARIABLE | HID_NULL_STATE),
        HID_UNIT(HID_UNIT_NONE),
        HID_REPORT_COUNT(1), HID_INPUT(HID_CONSTANT),

        /* bytes 3 to 6: left stick X and Y, right stick X and Y */
        HID_LOGICAL_MAX16(255), HID_PHYSICAL_MAX16(255),
        HID_USAGE(USAGE_X), HID_USAGE(USAGE_Y), HID_USAGE(USAGE_Z), HID_USAGE(USAGE_RZ),
        HID_REPORT_SIZE(8), HID_REPORT_COUNT(4),
        HID_INPUT(HID_VARIABLE),

        /* bytes 7 to 18: how hard 12 buttons are pressed */
        HID_USAGE_PAGE16(PAGE_VENDOR16),
        HID_USAGE(0x20), HID_USAGE(0x21), HID_USAGE(0x22), HID_USAGE(0x23),     /* the d-pad */
        HID_USAGE(0x24), HID_USAGE(0x25), HID_USAGE(0x26), HID_USAGE(0x27),     /* Y, X, A, B */
        HID_USAGE(0x28), HID_USAGE(0x29), HID_USAGE(0x2A), HID_USAGE(0x2B),     /* LB, RB, LT, RT */
        HID_REPORT_COUNT(12), HID_INPUT(HID_VARIABLE),

        /* the other two reports: 8 bytes each */
        HID_USAGE16(0x2621), HID_REPORT_COUNT(8), HID_FEATURE(HID_VARIABLE),
        HID_USAGE16(0x2621), HID_OUTPUT(HID_VARIABLE),

        /* bytes 19 to 26: 4 numbers of 10 bits, the motion sensors of a PS3 controller */
        HID_LOGICAL_MAX16(1023), HID_PHYSICAL_MAX16(1023),
        HID_USAGE(0x2C), HID_USAGE(0x2D), HID_USAGE(0x2E), HID_USAGE(0x2F),
        HID_REPORT_SIZE(16), HID_REPORT_COUNT(4),
        HID_INPUT(HID_VARIABLE),
    HID_END_COLLECTION,
};
/* clang-format on */

/* clang-format off */
/* struct small_report has names for these bytes. */
static const u8 report_desc_small[] = {
    HID_USAGE_PAGE(PAGE_DESKTOP),
    HID_USAGE(USAGE_GAMEPAD),
    HID_COLLECTION(HID_APPLICATION),
        HID_REPORT_ID(7),                               /* byte 0 */

        /* bytes 1 to 4: left stick X and Y, right stick X and Y */
        HID_USAGE(USAGE_POINTER),
        HID_COLLECTION(HID_PHYSICAL),
            HID_USAGE(USAGE_X), HID_USAGE(USAGE_Y), HID_USAGE(USAGE_Z), HID_USAGE(USAGE_RZ),
            HID_LOGICAL_MIN(0), HID_LOGICAL_MAX16(255),
            HID_REPORT_SIZE(8), HID_REPORT_COUNT(4),
            HID_INPUT(HID_VARIABLE),
        HID_END_COLLECTION,

        /* byte 5: the d-pad, 0 to 7 clockwise in steps of 45 degrees; 4 unused bits */
        HID_USAGE(USAGE_HAT_SWITCH),
        HID_LOGICAL_MIN(0), HID_LOGICAL_MAX(7),
        HID_PHYSICAL_MIN(0), HID_PHYSICAL_MAX16(315), HID_UNIT(HID_UNIT_DEGREES),
        HID_REPORT_SIZE(4), HID_REPORT_COUNT(1),
        HID_INPUT(HID_VARIABLE | HID_NULL_STATE),
        HID_REPORT_SIZE(4), HID_REPORT_COUNT(1), HID_INPUT(HID_CONSTANT),

        /* bytes 6 and 7: buttons */
        HID_USAGE_PAGE(PAGE_BUTTON), HID_USAGE_MIN(1), HID_USAGE_MAX(15),
        HID_LOGICAL_MIN(0), HID_LOGICAL_MAX(1),
        HID_REPORT_SIZE(1), HID_REPORT_COUNT(16),
        HID_INPUT(HID_VARIABLE),

        /* bytes 8 and 9: right and left trigger */
        HID_USAGE_PAGE(PAGE_SIMULATION),
        HID_LOGICAL_MIN(0), HID_LOGICAL_MAX16(255),
        HID_USAGE(USAGE_ACCELERATOR), HID_USAGE(USAGE_BRAKE),
        HID_REPORT_COUNT(2), HID_REPORT_SIZE(8),
        HID_INPUT(HID_VARIABLE),

        /* byte 10: unused */
        HID_REPORT_SIZE(8), HID_REPORT_COUNT(1), HID_INPUT(HID_CONSTANT),
    HID_END_COLLECTION,
};
/* clang-format on */

#define HID_CONFIG_DESC(report_desc, first_ep, second_ep, packet_size) \
  {                                                                    \
      USB_CONFIG_DESC(41, 500),                                        \
      USB_INTERFACE_DESC(2, CLASS_HID, 0, 0),                          \
      HID_DESC(report_desc),                                           \
      USB_INTERRUPT_ENDPOINT_DESC(first_ep, packet_size, 10),          \
      USB_INTERRUPT_ENDPOINT_DESC(second_ep, packet_size, 10),         \
  }
static const u8 config_desc[] = HID_CONFIG_DESC(report_desc, EP_OUT, EP_IN, 64);
static const u8 config_desc_small[] = HID_CONFIG_DESC(report_desc_small, EP_IN, EP_OUT, 32);
_Static_assert(sizeof config_desc == 41 && sizeof config_desc_small == 41, "total length");

USB_STRING(manufacturer, USB_MANUFACTURER);
USB_STRING(product, "Hunter Xbox dongle (PC mode)");

/* clang-format off */
/* Strings 4 and 5 aren't strings but descriptors. */
#define HID_DESCRIPTORS(device_desc, config_desc, report_desc) { \
    .device = USB_DATA(device_desc),                             \
    .config = USB_DATA(config_desc),                             \
    .string = {                                                  \
        [USB_STR_LANGUAGE] = USB_LANGUAGE,                       \
        [USB_STR_MANUFACTURER] = USB_STRING_DATA(manufacturer),  \
        [USB_STR_PRODUCT] = USB_STRING_DATA(product),            \
        [USB_STR_SERIAL] = USB_SERIAL,                           \
        [USB_STR_4] = USB_DATA(report_desc),                     \
        [USB_STR_5] = USB_DATA(config_desc),                     \
    },                                                           \
}
/* clang-format on */
const struct usb_descriptors hid_descriptors = HID_DESCRIPTORS(device_desc, config_desc, report_desc);
const struct usb_descriptors hid_small_descriptors = HID_DESCRIPTORS(device_desc_small, config_desc_small, report_desc_small);

/* ------------------------------------------------------------ reports */

static u8 g_hid_ready; /* the host has sent a SET_IDLE or an output report: only then reports go out */

static void send(const u8* report, u32 len) {
  if (usb_ep_busy(&g_usb_dev.in[EP_IN & 0x7F])) {
    return;
  }
  if (g_usb_dev.state == DEV_CONFIGURED && g_hid_ready) {
    usb_ep_transmit(&g_usb_dev, EP_IN, report, len);
  }
}

/* The d-pad as a hat switch: 0 = up, then clockwise, 8 = released. */
static u8 dpad_to_hat(void) {
  u32 left = g_pad.dpad & DPAD_LEFT, right = g_pad.dpad & DPAD_RIGHT;
  if (g_pad.dpad & DPAD_UP) {
    return right ? 1 : left ? 7 : 0;
  }
  if (g_pad.dpad & DPAD_DOWN) {
    return right ? 3 : left ? 5 : 4;
  }
  return left ? 6 : right ? 2 : 8;
}

static u8 pressure(u32 pressed) {
  return pressed ? 0xFF : 0;
}

/* The PS3 controller's report: see report_desc. */
struct ps3_report {
  u8 buttons1; /* X, A, B, Y, LB, RB, LT, RT */
  u8 buttons2; /* Back, Start, left and right stick, Guide */
  u8 dpad;
  u8 left_x, left_y, right_x, right_y;
  u8 pressure_right, pressure_left, pressure_up, pressure_down;
  u8 pressure_y, pressure_x, pressure_a, pressure_b;
  u8 pressure_lb, pressure_rb, trigger_l, trigger_r;
  u8 motion[8]; /* four 10-bit numbers, low byte first; the dongle has nothing for them */
};
_Static_assert(sizeof(struct ps3_report) == 27, "report length");

static void hid_send_report(u8* buf) {
  struct ps3_report* report = (struct ps3_report*)buf;
  report->buttons1 = (u8)(g_pad.face >> 4 | g_pad.misc << 4);
  report->buttons2 = (u8)(g_pad.misc >> 4 | g_pad.extra << 4);
  report->dpad = dpad_to_hat() | (g_pad.extra & 0x70);
  report->left_x = g_pad.left_x;
  report->left_y = g_pad.left_y;
  report->right_x = g_pad.right_x;
  report->right_y = g_pad.right_y;
  report->pressure_right = pressure(g_pad.dpad & DPAD_RIGHT);
  report->pressure_left = pressure(g_pad.dpad & DPAD_LEFT);
  report->pressure_up = pressure(g_pad.dpad & DPAD_UP);
  report->pressure_down = pressure(g_pad.dpad & DPAD_DOWN);
  report->pressure_y = pressure(g_pad.face & BTN_Y);
  report->pressure_x = pressure(g_pad.face & BTN_X);
  report->pressure_a = pressure(g_pad.face & BTN_A);
  report->pressure_b = pressure(g_pad.face & BTN_B);
  report->pressure_lb = pressure(g_pad.misc & BTN_LB);
  report->pressure_rb = pressure(g_pad.misc & BTN_RB);
  report->trigger_l = g_pad.trigger_l;
  report->trigger_r = g_pad.trigger_r;
  for (int i = 0; i < 8; i++) {
    report->motion[i] = 0;
  }
  report->motion[5] = 0x10; /* as in the official firmware */
  send(buf, sizeof *report);
}

/* The smaller one: see report_desc_small. */
struct small_report {
  u8 id;
  u8 left_x, left_y, right_x, right_y;
  u8 dpad;
  u8 buttons1, buttons2; /* S1_*, S2_* */
  u8 trigger_r, trigger_l;
  u8 unused;
};
_Static_assert(sizeof(struct small_report) == 11, "report length");
enum { S1_A = 0x01, S1_B = 0x02, S1_X = 0x08, S1_Y = 0x10, S1_LB = 0x40, S1_RB = 0x80 };
enum { S2_LT = 0x01, S2_RT = 0x02, S2_BACK = 0x04, S2_START = 0x08, S2_GUIDE = 0x10, S2_LS = 0x20, S2_RS = 0x40 };

static void hid_small_send_report(u8* buf) {
  struct small_report* report = (struct small_report*)buf;
  u8                   buttons1 = 0, buttons2 = 0;
  if (g_pad.face & BTN_A) {
    buttons1 |= S1_A;
  }
  if (g_pad.face & BTN_B) {
    buttons1 |= S1_B;
  }
  if (g_pad.face & BTN_X) {
    buttons1 |= S1_X;
  }
  if (g_pad.face & BTN_Y) {
    buttons1 |= S1_Y;
  }
  if (g_pad.misc & BTN_LB) {
    buttons1 |= S1_LB;
  }
  if (g_pad.misc & BTN_RB) {
    buttons1 |= S1_RB;
  }
  if (g_pad.misc & BTN_LT) {
    buttons2 |= S2_LT;
  }
  if (g_pad.misc & BTN_RT) {
    buttons2 |= S2_RT;
  }
  if (g_pad.misc & BTN_BACK) {
    buttons2 |= S2_BACK;
  }
  if (g_pad.misc & BTN_START) {
    buttons2 |= S2_START;
  }
  if (g_pad.extra & BTN_GUIDE) {
    buttons2 |= S2_GUIDE;
  }
  if (g_pad.misc & BTN_LS) {
    buttons2 |= S2_LS;
  }
  if (g_pad.misc & BTN_RS) {
    buttons2 |= S2_RS;
  }

  report->id = 7;
  report->left_x = g_pad.left_x;
  report->left_y = g_pad.left_y;
  report->right_x = g_pad.right_x;
  report->right_y = g_pad.right_y;
  report->dpad = dpad_to_hat();
  report->buttons1 = buttons1;
  report->buttons2 = buttons2;
  report->trigger_r = g_pad.trigger_r;
  report->trigger_l = g_pad.trigger_l;
  report->unused = 0;
  send(buf, sizeof *report);
}

static void hid_small_output_report(const u8* data, u32 len) {
  (void)data;
  (void)len;
  g_hid_ready = 1;
}

static void hid_output_report(const u8* data, u32 len) {
  if (data[0] == 2) { /* rumble */
    g_rumble_big = data[3] < 0x40 ? 0 : data[3];
    g_rumble_small = data[2] > 0x40;
  }
  hid_small_output_report(data, len);
}

/* ------------------------------------------------------------ requests */

static void hid_init(struct usb_dev* dev) {
  usbd_open_reports(dev, 0x40, 0);
  g_hid_ready = 0;
}

/* What the two modes don't share: the report descriptor and GET_REPORT. */
static void hid_requests(struct usb_dev* dev, const struct usb_setup* req, const u8* desc, u32 desc_len) {
  u32 type = req->bmRequestType & USB_TYPE_MASK;
  if (type == USB_TYPE_CLASS && req->bRequest == HID_SET_IDLE) {
    g_hid_ready = 1;
  }
  if (usbd_interface_request(dev, req)) {
    return;
  }

  if (type == USB_TYPE_STANDARD && req->bRequest == USB_GET_DESCRIPTOR) {
    usbd_ctl_send_data(dev, desc, desc_len);
  }
  if (type == USB_TYPE_CLASS && req->bRequest != HID_SET_REPORT) { /* (its data is ignored) */
    usbd_ctl_error(dev);
  }
}

static void hid_setup(struct usb_dev* dev, const struct usb_setup* req) {
  static const u8 report[8] = {0x21, 0x26, 0x02, 0x0F}; /* always the same answer */
  if ((req->bmRequestType & USB_TYPE_MASK) == USB_TYPE_CLASS && req->bRequest == HID_GET_REPORT) {
    usbd_ctl_send_data(dev, report, sizeof report);
  } else {
    hid_requests(dev, req, report_desc, sizeof report_desc);
  }
}

static void hid_small_setup(struct usb_dev* dev, const struct usb_setup* req) {
  hid_requests(dev, req, report_desc_small, sizeof report_desc_small);
}

const struct usb_class hid_class = {
    .init = hid_init,
    .deinit = usbd_close_reports,
    .setup = hid_setup,
    .send_report = hid_send_report,
    .output_report = hid_output_report,
};

const struct usb_class hid_small_class = {
    .init = hid_init,
    .deinit = usbd_close_reports,
    .setup = hid_small_setup,
    .send_report = hid_small_send_report,
    .output_report = hid_small_output_report,
};
