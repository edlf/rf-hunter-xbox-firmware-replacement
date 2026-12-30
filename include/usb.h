/* SPDX-License-Identifier: GPL-3.0-only */
/* USB, from the bottom up:
 *
 *   src/usb_drv.c        the registers: endpoints, FIFOs, the USB interrupt
 *   src/usb_requests.c   control transfers and standard requests
 *   src/usb_xbox.c, src/usb_x360.c, src/usb_hid.c
 *                        what the dongle can be: each mode has a table of
 *                        functions and one of descriptors
 *   src/usb_mode.c, src/host_detect.c
 *                        which of them it is
 */
#ifndef USB_H
#define USB_H

#include "hunter.h"
#include "usb_descriptors.h"

/* ---- modes ---- */
enum {
  USB_MODE_HID = 1,       /* PC gamepad */
  USB_MODE_X360 = 2,      /* Xbox 360 controller, for a PC */
  USB_MODE_XBOX = 6,      /* original Xbox controller: the one it starts in */
  USB_MODE_HID_SMALL = 8, /* PC gamepad with a smaller report */
};
extern u8 g_usb_mode;

/* ---- requests: their numbers are in usb_descriptors.h ---- */
struct usb_setup { /* standard 8-byte SETUP packet */
  u8  bmRequestType, bRequest;
  u16 wValue, wIndex, wLength;
};

/* ---- descriptors ---- */
struct usb_data {
  const void* data;
  u32         len;
};
#define USB_DATA(object) {&(object), sizeof(object)}

/* The maker, the same in every mode: flash.py recognises the dongle by it. */
#define USB_MANUFACTURER "Hunter Xbox open firmware"

/* A string descriptor called `name`, from a C string. The 0 at the end isn't sent. */
#define USB_STRING(name, text) USB_STRING_(name, text) /* so that text can be a macro */
#define USB_STRING_(name, text)       \
  static const struct {               \
    u8  len, type;                    \
    u16 letters[sizeof(u##text) / 2]; \
  } name = {sizeof(u##text), 3, u##text}
#define USB_STRING_DATA(name) {&(name), sizeof(name) - 2}

enum { USB_STR_LANGUAGE, USB_STR_MANUFACTURER, USB_STR_PRODUCT, USB_STR_SERIAL, USB_STR_4, USB_STR_5, USB_STR_COUNT };
struct usb_descriptors {
  struct usb_data device, config, string[USB_STR_COUNT];
};

extern const u8 usb_language_desc[4];  /* US English */
extern u8       g_usb_serial_desc[26]; /* from the chip's unique ID */
#define USB_LANGUAGE USB_DATA(usb_language_desc)
#define USB_SERIAL USB_DATA(g_usb_serial_desc)

/* A stick axis in an Xbox report: a signed 16-bit number, low byte first. Only the high byte is known. */
struct xbox_axis {
  u8 low, high;
};

/* ---- a mode's functions ---- */
struct usb_dev;
struct usb_class {
  void (*init)(struct usb_dev* dev); /* the host has chosen the configuration */
  void (*deinit)(struct usb_dev* dev);
  void (*setup)(struct usb_dev* dev, const struct usb_setup* req); /* class, vendor and interface requests */
  void (*send_report)(u8* buf);                                    /* builds the input report in buf and sends it */
  void (*output_report)(const u8* data, u32 len);                  /* one has arrived; at most 64 bytes */
  void (*control_data)(const u8* data, u32 len);                   /* optional: the data of a control request (if it is long, only the last packet) */
  void (*device_desc_read)(void);                                  /* optional: the host asks for the device descriptor */
};

extern const struct usb_class       xbox_class, x360_class, hid_class, hid_small_class;
extern const struct usb_descriptors xbox_descriptors, x360_descriptors, hid_descriptors, hid_small_descriptors;

/* ---- the device ---- */
struct usb_ep {
  u8  num; /* endpoint number without the direction bit */
  u8  is_stall;
  u8  double_buffered;
  u32 fifo; /* FIFO start address in bytes */
  u32 maxpacket;
  union {
    const u8* to_send; /* IN: the rest of the data */
    u8*       to_fill; /* OUT: where the next packet goes */
  };
  u32 rem_len;
  u32 xfer_count; /* OUT: bytes received so far */
  u32 total_len;
  u32 ctl_len; /* wLength of the current request (IN endpoint 0) */
};

enum { DEV_DEFAULT = 1, DEV_ADDRESSED = 2, DEV_CONFIGURED = 3, DEV_SUSPENDED = 4 };
enum { EP0_IDLE = 0, EP0_DATA_IN = 2, EP0_DATA_OUT = 3 };
struct usb_dev {
  u8            config;      /* current configuration */
  u8            state;       /* DEV_* */
  u8            saved_state; /* state before suspend */
  u8            address;
  u32           ep0_state; /* EP0_* */
  u32           remote_wakeup;
  u8            setup[8]; /* last SETUP packet, as received */
  struct usb_ep in[4];
  struct usb_ep out[4];
  const struct usb_class* class;
  const struct usb_descriptors* desc;
};
extern struct usb_dev g_usb_dev;
extern u8             g_usb_new_address; /* from SET_ADDRESS; the driver applies it after the status stage */

/* Every mode's report endpoints. */
enum { EP_IN = 0x81, EP_OUT = 0x02 };

/* Buffers, as big as a packet can get. */
extern u8 g_control_data[64]; /* data of a control request from the host */
extern u8 g_output_report[64];
extern u8 g_input_report[64];

/* ---- src/usb_mode.c ---- */
void usb_mode_init_default(void);
void usb_apply_pending_mode(void);
void usb_request_mode(u32 mode); /* the main loop switches */
void usb_mode_command(u32 mode);
void mode_combo_check(void);

/* ---- src/host_detect.c ---- */
void usb_host_detect_tick(void);
void usb_host_detect_reset(void);
void host_is_hid(void);

/* ---- src/usb_requests.c, for the driver's interrupt code ---- */
void usbd_data_out_stage(struct usb_dev* dev, u32 ep);
void usbd_data_in_stage(struct usb_dev* dev); /* endpoint 0 */
void usbd_setup_stage(struct usb_dev* dev);
void usbd_reset(struct usb_dev* dev);
void usbd_suspend(struct usb_dev* dev);
void usbd_resume(struct usb_dev* dev);

/* ---- src/usb_requests.c, for the modes ---- */
void usbd_init(struct usb_dev* dev, const struct usb_descriptors* desc, const struct usb_class* cls);
void usbd_ctl_send_data(struct usb_dev* dev, const void* buf, u32 len); /* buf must stay valid until it is sent */
void usbd_ctl_send_at_most(struct usb_dev* dev, const void* buf, u32 len, u32 wanted);
void usbd_ctl_prepare_rx(struct usb_dev* dev, u8* buf, u32 len);
void usbd_ctl_error(struct usb_dev* dev);
u32  usbd_interface_request(struct usb_dev* dev, const struct usb_setup* req);
void usbd_open_reports(struct usb_dev* dev, u32 in_packet, u32 in_double_buffered); /* EP_IN and EP_OUT */
void usbd_close_reports(struct usb_dev* dev);

/* ---- src/usb_drv.c ---- */
void usb_clock_init(void);
void usb_phy_init(void);
void usb_make_serial_string(void);
void usb_core_reset_state(struct usb_dev* dev);
void usb_disconnect(void);
void usb_soft_disconnect(void); /* the interrupt goes off too */
void usb_ep_set_fifo(struct usb_dev* dev, u32 ep, u32 double_buffered, u32 fifo);
void usb_ep_open(struct usb_dev* dev, u32 ep, u32 max_packet);
void usb_ep_close(u32 ep);
void usb_ep_prepare_rx(struct usb_dev* dev, u32 ep, u8* buf, u32 len);
void usb_ep_transmit(struct usb_dev* dev, u32 ep, const u8* buf, u32 len);
void usb_ep_stall(struct usb_dev* dev, u32 ep);
void usb_ep_clear_stall(struct usb_dev* dev, u32 ep);
u32  usb_ep_busy(const struct usb_ep* endpoint);
void usb_ep0_send_status(void); /* zero-length IN on endpoint 0 */
void usb_drop_unsent_report(void);

#endif
