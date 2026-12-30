/* SPDX-License-Identifier: GPL-3.0-only */
/* Original Xbox controller ("XID" device), USB mode 6: what the dongle starts as. */
#include "usb.h"

/* ------------------------------------------------------------ descriptors */

/* The ID of a Controller S. The Xbox only looks at the interface class. The dongle
 * also answers with the other strings. */
static const struct usb_device_desc device_desc = {
    .length = sizeof device_desc,
    .type = DESC_DEVICE,
    .usb_version = 0x0110,
    .packet_size = 64,
    .vendor = 0x045E,
    .product = 0x0289,
    .version = 0x0100,
    .serial_string = USB_STR_SERIAL,
    .configurations = 1,
};

enum { SUBCLASS_XID = 0x42 };
static const u8 config_desc[] = {
    USB_CONFIG_DESC(32, 100),
    USB_INTERFACE_DESC(2, CLASS_XID, SUBCLASS_XID, 0),
    USB_INTERRUPT_ENDPOINT_DESC(EP_IN, 32, 4),
    USB_INTERRUPT_ENDPOINT_DESC(EP_OUT, 32, 4),
};
_Static_assert(sizeof config_desc == 32, "total length");

/* ---- the answers to the vendor requests ---- */
enum { INPUT_REPORT_LEN = 20, OUTPUT_REPORT_LEN = 6 };
enum { XID_GAMEPAD = 1, XID_CONTROLLER_S = 2 }; /* type and subtype; subtype 1 is the "Duke" */
/* clang-format off */
static const u8 xid_desc[] = {
    16, DESC_XID,
    LE16(0x0100),                                       /* version 1.00 */
    XID_GAMEPAD, XID_CONTROLLER_S,
    INPUT_REPORT_LEN, OUTPUT_REPORT_LEN,
    LE16(0xFFFF), LE16(0xFFFF), LE16(0xFFFF), LE16(0xFFFF),     /* other product IDs: none */
};

/* Which bits of the reports are used: 1 = yes. The layout is that of the reports themselves. */
static const u8 input_bits[INPUT_REPORT_LEN] = {
    0x00, INPUT_REPORT_LEN,                             /* report ID, length */
    0xFF, 0x00,                                         /* d-pad, Start, Back, sticks pressed; unused */
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,                 /* pressure of A, B, X, Y, Black, White */
    0xFF, 0xFF,                                         /* left and right trigger */
    LE16(0xFFFF), LE16(0xFFFF),                         /* left stick X, Y */
    LE16(0xFFFF), LE16(0xFFFF),                         /* right stick X, Y */
};
static const u8 output_bits[OUTPUT_REPORT_LEN] = {
    0x00, OUTPUT_REPORT_LEN,                            /* report ID, length */
    LE16(0xFFFF), LE16(0xFFFF),                         /* the two rumble motors */
};
/* clang-format on */

USB_STRING(manufacturer, USB_MANUFACTURER);
USB_STRING(product, "Hunter Xbox dongle");
USB_STRING(interface, "HID Interface");

/* clang-format off */
const struct usb_descriptors xbox_descriptors = {
    .device = USB_DATA(device_desc),
    .config = USB_DATA(config_desc),
    .string = {
        [USB_STR_LANGUAGE] = USB_LANGUAGE,
        [USB_STR_MANUFACTURER] = USB_STRING_DATA(manufacturer),
        [USB_STR_PRODUCT] = USB_STRING_DATA(product),
        [USB_STR_SERIAL] = USB_SERIAL,
        [USB_STR_4] = USB_DATA(config_desc), /* not a string */
        [USB_STR_5] = USB_STRING_DATA(interface),
    },
};
/* clang-format on */

/* ------------------------------------------------------------ reports */

struct input_report {
  u8               id, length;
  u8               buttons; /* see xinput_buttons */
  u8               unused;
  u8               a, b, x, y, black, white; /* 0 = released, 0xFF = fully pressed */
  u8               trigger_l, trigger_r;
  struct xbox_axis left_x, left_y, right_x, right_y;
};
_Static_assert(sizeof(struct input_report) == INPUT_REPORT_LEN, "report length");

/* The low byte is 0xFF at the far end, so that the maximum is reached. */
static struct xbox_axis axis(u8 stick) {
  u8 high = stick_to_signed(stick);
  return (struct xbox_axis){.low = high == 0x7F ? 0xFF : 0x00, .high = high};
}

static void fill_input_report(struct input_report* report) {
  report->id = 0;
  report->length = INPUT_REPORT_LEN;
  report->buttons = xinput_buttons();
  report->unused = 0;
  report->a = g_pad.a;
  report->b = g_pad.b;
  report->x = g_pad.x;
  report->y = g_pad.y;
  report->black = (g_pad.misc & BTN_RB) ? 0xFF : g_pad.black;
  report->white = (g_pad.misc & BTN_LB) ? 0xFF : g_pad.white;
  report->trigger_l = g_pad.trigger_l;
  report->trigger_r = g_pad.trigger_r;
  report->left_x = axis(g_pad.left_x);
  report->left_y = axis(~g_pad.left_y); /* up is positive */
  report->right_x = axis(g_pad.right_x);
  report->right_y = axis(~g_pad.right_y);
}

static void xbox_send_report(u8* buf) {
  fill_input_report((struct input_report*)buf);
  usb_ep_transmit(&g_usb_dev, EP_IN, buf, INPUT_REPORT_LEN);
}

/* The strength of the motors: 16-bit numbers, low byte first. The small motor only knows on and off. */
struct rumble_report {
  u8 id, length;
  u8 big_low, big;
  u8 small_low, small;
};
_Static_assert(sizeof(struct rumble_report) == OUTPUT_REPORT_LEN, "report length");

/* It comes in one of two ways: in a SET_REPORT request, or as an output report. */
static void rumble(const u8* data, u32 len) {
  const struct rumble_report* report = (const struct rumble_report*)data;
  if (len < OUTPUT_REPORT_LEN || report->id != 0 || report->length != OUTPUT_REPORT_LEN) {
    return;
  }
  g_rumble_big = report->big;
  g_rumble_small = report->small ? 0xFF : 0;
}

/* ------------------------------------------------------------ requests */

static void xbox_init(struct usb_dev* dev) {
  usbd_open_reports(dev, 0x40, 1);
}

static void class_request(struct usb_dev* dev, const struct usb_setup* req) {
  switch (req->bRequest) {
    case HID_GET_REPORT:                                       /* what is pressed now */
      fill_input_report((struct input_report*)g_input_report); /* free to use: the USB interrupt sends reports too */
      usbd_ctl_send_at_most(dev, g_input_report, INPUT_REPORT_LEN, req->wLength);
      break;
    case HID_SET_REPORT: /* the data goes to rumble() */
      usbd_ctl_prepare_rx(dev, g_control_data, req->wLength);
      break;
    default:
      usbd_ctl_error(dev);
      break;
  }
}

static void vendor_request(struct usb_dev* dev, const struct usb_setup* req) {
  enum { INPUT_BITS = 1, OUTPUT_BITS = 2 };
  switch (req->wValue >> 8) {
    case INPUT_BITS:
      usbd_ctl_send_at_most(dev, input_bits, sizeof input_bits, req->wLength);
      break;
    case OUTPUT_BITS:
      usbd_ctl_send_at_most(dev, output_bits, sizeof output_bits, req->wLength);
      break;
    case DESC_XID:
      usbd_ctl_send_at_most(dev, xid_desc, sizeof xid_desc, req->wLength);
      break;
  }
}

static void xbox_setup(struct usb_dev* dev, const struct usb_setup* req) {
  if (usbd_interface_request(dev, req)) {
    return;
  }
  switch (req->bmRequestType & USB_TYPE_MASK) {
    case USB_TYPE_CLASS:
      class_request(dev, req);
      break;
    case USB_TYPE_VENDOR:
      vendor_request(dev, req);
      break;
  }
}

const struct usb_class xbox_class = {
    .init = xbox_init,
    .deinit = usbd_close_reports,
    .setup = xbox_setup,
    .send_report = xbox_send_report,
    .output_report = rumble,
    .control_data = rumble,
};
