/* SPDX-License-Identifier: GPL-3.0-only */
/* Control transfers and the standard USB requests (after ST's "USB-FS device
 * library"). The driver (src/usb_drv.c) calls this with what arrives on endpoint 0;
 * requests to the interface go on to the current mode.
 *
 * Two oddities are on purpose: request 0xA9 acts like CLEAR_FEATURE, and
 * CLEAR_FEATURE with an unknown feature gets no status.
 */
#include "chip.h"
#include "usb.h"

u8        g_usb_new_address;
static u8 g_host_read_product; /* and no other descriptor since: see src/host_detect.c */
static u8 g_answer[2];         /* for short answers: they are sent after the code here has returned */

/* What the host has set for the interface. It can read it back; nothing else uses it. */
static struct {
  u8 alternate, protocol, idle;
} g_interface;

const u8 usb_language_desc[4] = {sizeof usb_language_desc, DESC_STRING, LE16(0x0409) /* US English */};

void usbd_init(struct usb_dev* dev, const struct usb_descriptors* desc, const struct usb_class* cls) {
  usb_clock_init();
  dev->class = cls;
  dev->desc = desc;
  g_interface.alternate = g_interface.protocol = g_interface.idle = 0;
  usb_make_serial_string();
  usb_core_reset_state(dev);
  usb_phy_init();
  irq_enable(IRQ_USB, 1);
}

/* ---------------------------------------------------------------- control transfers */

void usbd_ctl_error(struct usb_dev* dev) {
  usb_ep_stall(dev, 0);
}

void usbd_ctl_prepare_rx(struct usb_dev* dev, u8* buf, u32 len) {
  dev->out[0].to_fill = buf;
  dev->out[0].rem_len = len;
  dev->ep0_state = EP0_DATA_OUT;
}

void usbd_ctl_send_data(struct usb_dev* dev, const void* buf, u32 len) {
  dev->in[0].total_len = len;
  dev->in[0].to_send = buf;
  dev->in[0].rem_len = len;
  dev->ep0_state = EP0_DATA_IN;
}

void usbd_ctl_send_at_most(struct usb_dev* dev, const void* buf, u32 len, u32 wanted) {
  usbd_ctl_send_data(dev, buf, len < wanted ? len : wanted);
}

/* The driver sent a packet on endpoint 0. */
void usbd_data_in_stage(struct usb_dev* dev) {
  if (dev->ep0_state != EP0_DATA_IN) {
    return;
  }
  const struct usb_ep* endpoint = &dev->in[0];
  u32                  total = endpoint->total_len;
  if (endpoint->rem_len != 0) {
    usb_ep_transmit(dev, 0, endpoint->to_send, (u16)endpoint->rem_len);
  } else if (total % endpoint->maxpacket == 0 && total >= endpoint->maxpacket && total <= endpoint->ctl_len) {
    usb_ep_transmit(dev, 0, 0, 0); /* an empty packet says that it was the end */
  }
}

/* The driver received a packet on endpoint ep. */
void usbd_data_out_stage(struct usb_dev* dev, u32 ep) {
  if (ep != 0) {
    if (dev->state == DEV_CONFIGURED) {
      dev->class->output_report(g_output_report, dev->out[EP_OUT].xfer_count);
    }
    usb_ep_prepare_rx(dev, EP_OUT, g_output_report, sizeof g_output_report); /* for the next one */
    return;
  }
  if (dev->ep0_state != EP0_DATA_OUT) {
    return;
  }
  struct usb_ep* endpoint = &dev->out[0];
  if (endpoint->rem_len > endpoint->maxpacket) {
    usb_ep_prepare_rx(dev, 0, g_control_data, (u16)endpoint->rem_len); /* to the start again: there is only room for one packet */
    return;
  }
  endpoint->rem_len = 0;
  dev->ep0_state = EP0_IDLE;
  if (dev->class->control_data) {
    dev->class->control_data(g_control_data, endpoint->xfer_count);
  }
}

/* ---------------------------------------------------------------- report endpoints
 * Interrupt endpoints, the same two in every mode. */

void usbd_open_reports(struct usb_dev* dev, u32 in_packet, u32 in_double_buffered) {
  usb_ep_set_fifo(dev, EP_IN, in_double_buffered, 0x80);
  usb_ep_set_fifo(dev, EP_OUT, 0, 0xC0);
  usb_ep_open(dev, EP_IN, in_packet);
  usb_ep_open(dev, EP_OUT, 0x40);
  usb_ep_prepare_rx(dev, 0, g_control_data, sizeof g_control_data);
  usb_ep_prepare_rx(dev, EP_OUT, g_output_report, sizeof g_output_report);
}

void usbd_close_reports(struct usb_dev* dev) {
  (void)dev;
  usb_ep_close(EP_IN);
  usb_ep_close(EP_OUT);
}

/* ---------------------------------------------------------------- bus events */

/* Endpoint 0 back to 64 bytes, state default. */
void usbd_reset(struct usb_dev* dev) {
  usb_ep_set_fifo(dev, 0x00, 0, 0);
  usb_ep_set_fifo(dev, 0x80, 0, 0x40);
  usb_ep_open(dev, 0x00, 0x40);
  usb_ep_open(dev, 0x80, 0x40);
  dev->ep0_state = EP0_IDLE;
  dev->state = DEV_DEFAULT;
}

void usbd_suspend(struct usb_dev* dev) {
  dev->saved_state = dev->state;
  dev->state = DEV_SUSPENDED;
  usb_drop_unsent_report();
}

void usbd_resume(struct usb_dev* dev) {
  dev->state = dev->saved_state;
}

/* ---------------------------------------------------------------- GET_DESCRIPTOR */

/* String 0xFF doesn't exist, and no console asks for it: flash.py uses it to send
 * commands. wIndex is
 *   "ue"            go to update mode
 *   "cr"            read the stick calibration
 *   "co"            switch it off until "cr" or a restart, so that calibrate.py can measure
 *   "m" and a mode  change to that USB mode
 * "cr" and "co" are answered with the calibration, the others not at all. */
static void computer_command(struct usb_dev* dev, const struct usb_setup* req) {
  if ((u8)req->wLength != 0xFF) {
    return;
  }
  if (req->wIndex == ('e' << 8 | 'u')) {
    g_update_wanted = 1;
  }
  if (req->wIndex >> 8 == 'c') {
    if ((u8)req->wIndex == 'o') {
      stick_cal_off();
    } else {
      stick_cal_load();
    }
    usbd_ctl_send_data(dev, &g_stick_cal, sizeof g_stick_cal);
  }
  if (req->wIndex >> 8 == 'm') {
    usb_mode_command((u8)req->wIndex);
  }
}

static void get_descriptor(struct usb_dev* dev, const struct usb_setup* req) {
  u8                     type = req->wValue >> 8, idx = (u8)req->wValue;
  const struct usb_data* descriptor;

  switch (type) {
    case DESC_DEVICE:
      descriptor = &dev->desc->device;
      g_host_read_product = 0;
      if (dev->class->device_desc_read) {
        dev->class->device_desc_read();
      }
      break;
    case DESC_CONFIG:
      descriptor = &dev->desc->config;
      g_host_read_product = 0;
      break;
    case DESC_STRING:
      if (idx == 0xFF) {
        computer_command(dev, req);
      }
      if (idx >= USB_STR_COUNT) {
        return;
      }
      descriptor = &dev->desc->string[idx];
      if (idx == USB_STR_PRODUCT) {
        g_host_read_product = 1;
      }
      break;
    default:
      usbd_ctl_error(dev);
      return;
  }
  u32 len = descriptor->len;
  if (type == DESC_DEVICE && req->wLength == 0x40) {
    len = 8; /* first request after reset */
  }
  if (len != 0 && req->wLength != 0) {
    usbd_ctl_send_at_most(dev, descriptor->data, len, req->wLength);
  }
}

/* ---------------------------------------------------------------- requests to the device */

static void get_status(struct usb_dev* dev) {
  if (dev->state != DEV_ADDRESSED && dev->state != DEV_CONFIGURED) {
    usbd_ctl_error(dev);
    return;
  }
  g_answer[0] = dev->remote_wakeup ? 2 : 0;
  usbd_ctl_send_data(dev, g_answer, 2);
}

static void clear_feature(struct usb_dev* dev, const struct usb_setup* req) {
  if (dev->state != DEV_ADDRESSED && dev->state != DEV_CONFIGURED) {
    usbd_ctl_error(dev);
    return;
  }
  int remote_wakeup = req->wValue == 1;
  if (remote_wakeup) {
    dev->remote_wakeup = 0;
  }
  dev->class->setup(dev, req);
  if (remote_wakeup) {
    usb_ep0_send_status();
  }
}

static void set_feature(struct usb_dev* dev, const struct usb_setup* req) {
  if (req->wValue != 1) {
    return;
  }
  dev->remote_wakeup = 1;
  dev->class->setup(dev, req);
  usb_ep0_send_status();
}

static void set_address(struct usb_dev* dev, const struct usb_setup* req) {
  if (req->wIndex != 0 || req->wLength != 0 || dev->state == DEV_CONFIGURED) {
    usbd_ctl_error(dev);
    return;
  }
  g_usb_new_address = dev->address = req->wValue & 0x7F;
  dev->state = dev->address ? DEV_ADDRESSED : DEV_DEFAULT;
}

static void get_configuration(struct usb_dev* dev, const struct usb_setup* req) {
  if (req->wLength != 1 || (dev->state != DEV_ADDRESSED && dev->state != DEV_CONFIGURED)) {
    usbd_ctl_error(dev);
    return;
  }
  g_answer[0] = 0;
  usbd_ctl_send_data(dev, dev->state == DEV_CONFIGURED ? &dev->config : g_answer, 1);
}

static void set_configuration(struct usb_dev* dev, const struct usb_setup* req) {
  u8 config = (u8)req->wValue; /* 0 = none, or 1 */
  if (config > 1 || (dev->state != DEV_ADDRESSED && dev->state != DEV_CONFIGURED)) {
    usbd_ctl_error(dev);
    return;
  }
  if (dev->state == DEV_ADDRESSED) {
    if (config) {
      dev->config = config;
      dev->state = DEV_CONFIGURED;
      dev->class->init(dev);
    }
  } else if (config == 0) {
    dev->state = DEV_ADDRESSED;
    dev->config = 0;
    dev->class->deinit(dev);
  } else if (config != dev->config) {
    dev->class->deinit(dev);
    dev->config = config;
    dev->class->init(dev);
  }
  usb_ep0_send_status();
}

static void device_request(struct usb_dev* dev, const struct usb_setup* req) {
  switch (req->bRequest) {
    case USB_GET_STATUS:
      get_status(dev);
      break;
    case USB_CLEAR_FEATURE:
    case 0xA9:
      clear_feature(dev, req);
      break;
    case USB_SET_FEATURE:
      set_feature(dev, req);
      break;
    case USB_SET_ADDRESS:
      set_address(dev, req);
      break;
    case USB_GET_DESCRIPTOR:
      get_descriptor(dev, req);
      break;
    case USB_GET_CONFIGURATION:
      get_configuration(dev, req);
      break;
    case USB_SET_CONFIGURATION:
      set_configuration(dev, req);
      usb_ep_transmit(dev, EP_IN, 0, 0); /* the first report follows when this is collected */
      if (g_host_read_product && g_usb_mode != USB_MODE_HID_SMALL) {
        host_is_hid();
      }
      break;
    default:
      usbd_ctl_error(dev);
      break;
  }
}

/* ---------------------------------------------------------------- requests to the interface */

static void interface_request(struct usb_dev* dev, const struct usb_setup* req) {
  if (dev->state == DEV_CONFIGURED && (u8)req->wIndex <= 4) {
    dev->class->setup(dev, req);
  } else {
    usbd_ctl_error(dev);
  }
}

/* The requests that every mode answers alike. Returns 1 if this was one. */
u32 usbd_interface_request(struct usb_dev* dev, const struct usb_setup* req) {
  switch (req->bmRequestType & USB_TYPE_MASK) {
    case USB_TYPE_STANDARD:
      switch (req->bRequest) {
        case USB_GET_INTERFACE:
          usbd_ctl_send_data(dev, &g_interface.alternate, 1);
          return 1;
        case USB_SET_INTERFACE:
          g_interface.alternate = (u8)req->wValue;
          return 1;
      }
      break;
    case USB_TYPE_CLASS:
      switch (req->bRequest) {
        case HID_GET_IDLE:
          usbd_ctl_send_data(dev, &g_interface.idle, 1);
          return 1;
        case HID_SET_IDLE:
          g_interface.idle = req->wValue >> 8;
          return 1;
        case HID_GET_PROTOCOL:
          usbd_ctl_send_data(dev, &g_interface.protocol, 1);
          return 1;
        case HID_SET_PROTOCOL:
          g_interface.protocol = (u8)req->wValue;
          return 1;
      }
      break;
  }
  return 0;
}

/* ---------------------------------------------------------------- requests to an endpoint */

static void endpoint_request(struct usb_dev* dev, const struct usb_setup* req) {
  u8  ep = (u8)req->wIndex, request = req->bRequest;
  int is_ep0 = ep == 0x00 || ep == 0x80;

  if (request != USB_GET_STATUS && request != USB_CLEAR_FEATURE && request != USB_SET_FEATURE) {
    return;
  }
  if (dev->state == DEV_ADDRESSED) {
    if (!is_ep0) {
      usb_ep_stall(dev, ep);
    }
    return;
  }
  if (dev->state != DEV_CONFIGURED) {
    usbd_ctl_error(dev);
    return;
  }
  if (request == USB_GET_STATUS) {
    const struct usb_ep* endpoint = (ep & 0x80) ? &dev->in[ep & 3] : &dev->out[ep & 3];
    g_answer[0] = endpoint->is_stall ? 1 : 0;
    usbd_ctl_send_data(dev, g_answer, 2);
    return;
  }
  if (req->wValue == 0 && !is_ep0) { /* ENDPOINT_HALT */
    if (request == USB_CLEAR_FEATURE) {
      usb_ep_clear_stall(dev, ep);
    } else {
      usb_ep_stall(dev, ep);
    }
  }
  dev->class->setup(dev, req);
  usb_ep0_send_status();
}

/* ---------------------------------------------------------------- */

/* The driver received a SETUP packet (in dev->setup). */
void usbd_setup_stage(struct usb_dev* dev) {
  const u8*        setup = dev->setup;
  struct usb_setup req = {
      .bmRequestType = setup[0],
      .bRequest = setup[1],
      .wValue = (u16)(setup[2] | setup[3] << 8),
      .wIndex = (u16)(setup[4] | setup[5] << 8),
      .wLength = (u16)(setup[6] | setup[7] << 8),
  };
  dev->in[0].ctl_len = req.wLength;
  switch (req.bmRequestType & USB_FOR_MASK) {
    case USB_FOR_DEVICE:
      device_request(dev, &req);
      break;
    case USB_FOR_INTERFACE:
      interface_request(dev, &req);
      break;
    case USB_FOR_ENDPOINT:
      endpoint_request(dev, &req);
      break;
    default:
      usb_ep_stall(dev, req.bmRequestType & USB_FROM_DEVICE);
      break;
  }
}
