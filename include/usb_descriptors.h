/* SPDX-License-Identifier: GPL-3.0-only */
/* Names for the numbers in USB requests and descriptors, for the firmware and the bootloader. The
 * macros for descriptors stand for the bytes themselves and go into a u8 array. */
#ifndef USB_DESCRIPTORS_H
#define USB_DESCRIPTORS_H

#include "chip.h"

/* ---- requests ----
 * bmRequestType: direction | type | whom it is for */
enum { USB_FROM_DEVICE = 0x80 /* the host wants data */ };
enum { USB_TYPE_MASK = 0x60, USB_TYPE_STANDARD = 0x00, USB_TYPE_CLASS = 0x20, USB_TYPE_VENDOR = 0x40 };
/* standard requests */
enum {
  USB_GET_STATUS = 0,
  USB_CLEAR_FEATURE = 1,
  USB_SET_FEATURE = 3,
  USB_SET_ADDRESS = 5,
  USB_GET_DESCRIPTOR = 6,
  USB_GET_CONFIGURATION = 8,
  USB_SET_CONFIGURATION = 9,
  USB_GET_INTERFACE = 10,
  USB_SET_INTERFACE = 11,
};
/* HID class requests */
enum {
  HID_GET_REPORT = 1,
  HID_GET_IDLE = 2,
  HID_GET_PROTOCOL = 3,
  HID_SET_REPORT = 9,
  HID_SET_IDLE = 10,
  HID_SET_PROTOCOL = 11,
};
enum { USB_FOR_MASK = 0x1F, USB_FOR_DEVICE = 0, USB_FOR_INTERFACE = 1, USB_FOR_ENDPOINT = 2 };

/* ---- descriptors ---- */
#define LE16(value) (value) & 0xFF, (value) >> 8 /* a 16-bit number, low byte first */

/* descriptor types */
enum {
  DESC_DEVICE = 0x01,
  DESC_CONFIG = 0x02,
  DESC_STRING = 0x03,
  DESC_INTERFACE = 0x04,
  DESC_ENDPOINT = 0x05,
  DESC_HID = 0x21,
  DESC_HID_REPORT = 0x22,
  DESC_XID = 0x42,
};
enum { CLASS_HID = 0x03, CLASS_XID = 0x58, CLASS_VENDOR = 0xFF }; /* XID: original Xbox controller */

struct __attribute__((packed)) usb_device_desc {
  u8  length, type;
  u16 usb_version;              /* 0x0110 = 1.1 */
  u8 class, subclass, protocol; /* 0: each interface has its own */
  u8  packet_size;              /* of endpoint 0 */
  u16 vendor, product, version;
  u8  manufacturer_string, product_string, serial_string; /* 0 = none */
  u8  configurations;
};

/* total: length of all descriptors of the configuration together. Powered by the USB port. */
#define USB_CONFIG_DESC(total, milliamps) 9, DESC_CONFIG, LE16(total), 1 /* interface */, 1 /* number */, 0 /* string */, 0x80, (milliamps) / 2
#define USB_INTERFACE_DESC(endpoints, class, subclass, protocol) \
  9, DESC_INTERFACE, 0 /* number */, 0 /* alternate */, endpoints, class, subclass, protocol, 0 /* string */
#define USB_INTERRUPT_ENDPOINT_DESC(address, packet_size, milliseconds) 7, DESC_ENDPOINT, address, 3 /* interrupt */, LE16(packet_size), milliseconds
#define HID_DESC(report_desc) 9, DESC_HID, LE16(0x0111) /* HID 1.11 */, 0 /* country */, 1, DESC_HID_REPORT, LE16(sizeof(report_desc))

/* ---- HID report descriptors ----
 * A list of settings, which stay until they are changed. HID_INPUT, HID_OUTPUT and HID_FEATURE
 * then add HID_REPORT_COUNT fields of HID_REPORT_SIZE bits each to that report. */
/* clang-format off */
#define HID_USAGE_PAGE(page)     0x05, page         /* what kind of usages follow */
#define HID_USAGE_PAGE16(page)   0x06, LE16(page)
#define HID_USAGE(usage)         0x09, usage        /* what the next field is */
#define HID_USAGE16(usage)       0x0A, LE16(usage)
#define HID_USAGE_MIN(usage)     0x19, usage
#define HID_USAGE_MAX(usage)     0x29, usage
#define HID_LOGICAL_MIN(value)       0x15, value            /* the numbers in the report... */
#define HID_LOGICAL_MAX(value)       0x25, value
#define HID_LOGICAL_MAX16(value)     0x26, LE16(value)
#define HID_PHYSICAL_MIN(value)      0x35, value            /* ...and what they mean, in HID_UNIT */
#define HID_PHYSICAL_MAX(value)      0x45, value
#define HID_PHYSICAL_MAX16(value)    0x46, LE16(value)
#define HID_UNIT(unit)           0x65, unit
#define HID_REPORT_ID(id)        0x85, id
#define HID_REPORT_SIZE(bits)    0x75, bits
#define HID_REPORT_COUNT(fields) 0x95, fields
#define HID_COLLECTION(kind)     0xA1, kind
#define HID_END_COLLECTION       0xC0
#define HID_INPUT(kind)          0x81, kind         /* to the host */
#define HID_OUTPUT(kind)         0x91, kind         /* from the host */
#define HID_FEATURE(kind)        0xB1, kind
/* clang-format on */

enum { HID_CONSTANT = 0x01 /* unused bits */, HID_VARIABLE = 0x02, HID_NULL_STATE = 0x40 /* may be out of range: released */ };
enum { HID_PHYSICAL = 0x00, HID_APPLICATION = 0x01 }; /* HID_COLLECTION */
enum { HID_UNIT_NONE = 0x00, HID_UNIT_DEGREES = 0x14 };
enum { PAGE_DESKTOP = 0x01, PAGE_SIMULATION = 0x02, PAGE_BUTTON = 0x09, PAGE_VENDOR = 0xFF, PAGE_VENDOR16 = 0xFF00 };
/* PAGE_DESKTOP */
enum {
  USAGE_POINTER = 0x01,
  USAGE_GAMEPAD = 0x05,
  USAGE_X = 0x30,
  USAGE_Y = 0x31,
  USAGE_Z = 0x32,
  USAGE_RZ = 0x35,
  USAGE_HAT_SWITCH = 0x39,
};
enum { USAGE_ACCELERATOR = 0xC4, USAGE_BRAKE = 0xC5 }; /* PAGE_SIMULATION */

#endif
