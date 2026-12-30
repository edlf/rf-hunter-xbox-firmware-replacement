/* SPDX-License-Identifier: GPL-3.0-only */
/* USB for the bootloader: a HID device that exchanges 64-byte packets on endpoint 1, with the
 * ID of the official bootloader, so that the same tools find it. src/usb_drv.c describes the
 * USB block. No interrupts are used: usb_poll() looks whether one would have come. */
#include "boot.h"
#include "../include/usb_descriptors.h"
#include "../include/usb_registers.h"

struct setup {
  u8  type, request;
  u16 value, index, length;
};

/* ------------------------------------------------------------ descriptors */

static const struct usb_device_desc k_device = {
    .length = sizeof k_device,
    .type = DESC_DEVICE,
    .usb_version = 0x0110,
    .packet_size = 64,
    .vendor = 0x0918,
    .product = 0x0601,
    .version = 0x0200,
    .manufacturer_string = 1,
    .product_string = 2,
    .serial_string = 3,
    .configurations = 1,
};
/* clang-format off */
static const u8 k_report[] = {
    HID_USAGE_PAGE(PAGE_VENDOR),
    HID_USAGE(0xFF),
    HID_COLLECTION(HID_APPLICATION),
        /* packets to the computer: 64 bytes */
        HID_USAGE_MIN(0), HID_USAGE_MAX(0xFF),
        HID_LOGICAL_MIN(0), HID_LOGICAL_MAX(0xFF),
        HID_REPORT_SIZE(8), HID_REPORT_COUNT(PACKET_SIZE),
        HID_INPUT(HID_VARIABLE),
        /* packets from the computer: the same */
        HID_USAGE_MIN(0), HID_USAGE_MAX(0xFF),
        HID_OUTPUT(HID_VARIABLE),
    HID_END_COLLECTION,
};
/* clang-format on */
static const u8 k_hid[] = {HID_DESC(k_report)};
static const u8 k_config[] = {
    USB_CONFIG_DESC(41, 500),
    USB_INTERFACE_DESC(2, CLASS_HID, 0, 0),
    HID_DESC(k_report),
    USB_INTERRUPT_ENDPOINT_DESC(0x81, PACKET_SIZE, 1), /* endpoint 1, to the computer */
    USB_INTERRUPT_ENDPOINT_DESC(0x01, PACKET_SIZE, 1), /* endpoint 1, from the computer */
};
_Static_assert(sizeof k_config == 41);

static u8 g_string[PACKET_SIZE];

static void string_from_text(const char* text) {
  u32 length = 2;
  for (; *text; length += 2) {
    g_string[length] = *text++;
  }
  g_string[0] = length;
}

static u32 put_hex(u32 at, u32 value, u32 digits) /* the highest digits */
{
  for (; digits; digits--, at += 2, value <<= 4) {
    g_string[at] = "0123456789ABCDEF"[value >> 28];
  }
  return at;
}

/* Every string is shorter than a packet. Returns 0 if there is none with this number. */
static const u8* string_descriptor(u32 number) {
  for (u32 i = 0; i < sizeof g_string; i++) {
    g_string[i] = 0;
  }
  switch (number) {
    case 0:
      g_string[0] = 4;
      g_string[2] = 0x09;
      g_string[3] = 0x04;
      break; /* English */
    case 1:
      string_from_text("Hunter open firmware");
      break;
    case 2:
      string_from_text("Xbox dongle bootloader");
      break;
    case 3:
      g_string[0] = put_hex(put_hex(2, CHIP_UID[0] + CHIP_UID[2], 8), CHIP_UID[1], 4);
      break; /* like the firmware */
    default:
      return 0;
  }
  g_string[1] = DESC_STRING;
  return g_string;
}

/* ------------------------------------------------------------ endpoint 0 */

enum { NO_ADDRESS = 0xFF };
static u8 g_new_address, g_configured;

static void read_fifo(u32 fifo, u8* to, u32 count) {
  while (count--) {
    *to++ = USB(fifo);
  }
}
static void write_fifo(u32 fifo, const u8* from, u32 count) {
  while (count--) {
    USB(fifo) = *from++;
  }
}

/* Answers a request with `length` bytes, fewer than 64 and at most what the computer asked for. */
static void answer(const struct setup* setup, const void* data, u32 length) {
  if (length > setup->length) {
    length = setup->length;
  }
  if (length == 0) {
    USB(CSR0) = CSR0_RX_DONE | CSR0_DATA_END;
    return;
  }
  USB(CSR0) = CSR0_RX_DONE;
  write_fifo(FIFO0, data, length);
  USB(CSR0) = CSR0_TX_READY | CSR0_DATA_END;
}

static void refuse(void) {
  USB(CSR0) = CSR0_RX_DONE | CSR0_SEND_STALL;
}

static void open_endpoint_1(void) {
  USB(INDEX) = 1;
  USB(TXMAXP) = PACKET_SIZE / 8;
  USB(TXCSRH) = (USB(TXCSRH) & ~TXH_ISO) | TXH_MODE_IN;
  USB(RXMAXP) = PACKET_SIZE / 8;
  USB(RXCSRH) = USB(RXCSRH) & ~RXH_ISO;
  USB(INDEX) = 0;
}

static void clear_halt(u32 endpoint) /* both sides start again with DATA0 */
{
  USB(INDEX) = 1;
  if (endpoint & 0x80) {
    USB(TXCSRL) = TX_CLEAR_TOGGLE;
  } else {
    USB(RXCSRL) = RX_CLEAR_TOGGLE;
  }
  USB(INDEX) = 0;
}

static void get_descriptor(const struct setup* setup) {
  const u8* descriptor;
  switch (setup->value >> 8) {
    case DESC_DEVICE:
      answer(setup, &k_device, sizeof k_device);
      return;
    case DESC_CONFIG:
      answer(setup, k_config, sizeof k_config);
      return;
    case DESC_STRING:
      descriptor = string_descriptor(setup->value & 0xFF);
      if (descriptor) {
        answer(setup, descriptor, descriptor[0]);
      } else {
        refuse();
      }
      return;
    case DESC_HID:
      answer(setup, k_hid, sizeof k_hid);
      return;
    case DESC_HID_REPORT:
      answer(setup, k_report, sizeof k_report);
      return;
    default:
      refuse();
  }
}

static void request(const struct setup* setup) {
  static const u8 zeros[2];
#define TO(whom, request) ((USB_FOR_##whom) << 8 | (request))
#define FROM(whom, request) ((USB_FROM_DEVICE | USB_FOR_##whom) << 8 | (request))
#define HID_TO_INTERFACE(request) ((USB_TYPE_CLASS | USB_FOR_INTERFACE) << 8 | (request))
#define HID_FROM_INTERFACE(request) ((USB_FROM_DEVICE | USB_TYPE_CLASS | USB_FOR_INTERFACE) << 8 | (request))
  switch (setup->type << 8 | setup->request) {
    case FROM(DEVICE, USB_GET_DESCRIPTOR):
    case FROM(INTERFACE, USB_GET_DESCRIPTOR):
      get_descriptor(setup);
      break;
    case TO(DEVICE, USB_SET_ADDRESS):
      g_new_address = setup->value & 0x7F; /* valid after this request: see ep0 */
      answer(setup, 0, 0);
      break;
    case TO(DEVICE, USB_SET_CONFIGURATION):
      if (setup->value > 1) {
        refuse();
        break;
      }
      g_configured = setup->value;
      if (g_configured) {
        open_endpoint_1();
      }
      answer(setup, 0, 0);
      break;
    case TO(ENDPOINT, USB_CLEAR_FEATURE):
      if (setup->index & 0x7F) {
        clear_halt(setup->index);
      }
      answer(setup, 0, 0);
      break;
    case FROM(DEVICE, USB_GET_CONFIGURATION):
      answer(setup, &g_configured, 1);
      break;

    /* These have only one answer here. */
    case FROM(DEVICE, USB_GET_STATUS):
    case FROM(INTERFACE, USB_GET_STATUS):
    case FROM(ENDPOINT, USB_GET_STATUS):
      answer(setup, zeros, 2);
      break;
    case FROM(INTERFACE, USB_GET_INTERFACE):
    case HID_FROM_INTERFACE(HID_GET_IDLE):
    case HID_FROM_INTERFACE(HID_GET_PROTOCOL):
      answer(setup, zeros, 1);
      break;
    case TO(INTERFACE, USB_SET_INTERFACE):
    case HID_TO_INTERFACE(HID_SET_IDLE):
    case HID_TO_INTERFACE(HID_SET_PROTOCOL):
      answer(setup, 0, 0);
      break;
    default:
      refuse();
  }
#undef TO
#undef FROM
#undef HID_TO_INTERFACE
#undef HID_FROM_INTERFACE
}

static void ep0(void) {
  USB(INDEX) = 0;
  u32 csr = USB(CSR0);
  if (!(csr & CSR0_RX_READY) && g_new_address != NO_ADDRESS) {
    USB(FADDR) = g_new_address;
    g_new_address = NO_ADDRESS;
  }
  if (csr & CSR0_SENT_STALL) {
    USB(CSR0) = 0;
  }
  if (csr & CSR0_SETUP_END) {
    USB(CSR0) = CSR0_SETUP_END_DONE;
  }
  if (!(csr & CSR0_RX_READY)) {
    return;
  }
  _Alignas(4) u8 setup[8];
  read_fifo(FIFO0, setup, sizeof setup);
  request((const struct setup*)setup);
}

/* ------------------------------------------------------------ the packets */

u32 usb_receive(u8* packet) {
  USB(INDEX) = 1;
  if (!(USB(RXCSRL) & RX_READY)) {
    return 0;
  }
  u32 length = USB(COUNT0);
  if (length <= PACKET_SIZE) {
    read_fifo(FIFO1, packet, length);
  }
  USB(RXCSRL) = 0; /* the next one may come */
  return length == PACKET_SIZE;
}

void usb_send(const u8* packet) {
  USB(INDEX) = 1;
  if (USB(TXCSRL) & TX_READY) {
    USB(TXCSRL) = TX_FLUSH; /* nobody waits for the last answer any more */
  }
  write_fifo(FIFO1, packet, PACKET_SIZE);
  USB(TXCSRL) = TX_READY;
}

u32 usb_sent(void) {
  USB(INDEX) = 1;
  return !(USB(TXCSRL) & (TX_READY | TX_NOT_EMPTY));
}

/* ------------------------------------------------------------ start, stop, bus reset */

static void bus_reset(void) {
  g_new_address = NO_ADDRESS;
  g_configured = 0;
  USB(INDEX) = 1;
  USB(TXCSRL) = TX_CLEAR_TOGGLE | TX_FLUSH;
  USB(RXCSRL) = RX_CLEAR_TOGGLE | RX_FLUSH;
}

void usb_poll(void) {
  if (!(NVIC_SET_PENDING & 1u << IRQ_USB)) {
    return;
  }
  NVIC_CLEAR_PENDING = 1u << IRQ_USB;
  u32 in = USB(INTRIN); /* reading these clears them */
  (void)USB(INTROUT);
  if (USB(INTRUSB) & INT_RESET) {
    bus_reset();
  }
  if (in & 1) {
    ep0();
  }
}

void usb_start(void) {
  g_new_address = NO_ADDRESS;
  USB_CTRL &= ~USB_PULLUP_OFF;
  PART_CLOCK_ON = PART_USB;
  PART_RESET_ON = PART_USB;
  delay(DELAY_MS(32));
  PART_RESET_OFF = PART_USB;
  USB(POWER) = 0;
  USB(INTRUSBE) = INT_USED;
}

void usb_stop(void) /* to the computer it looks unplugged */
{
  USB_CTRL |= USB_PULLUP_OFF;
  delay(DELAY_MS(20));
  PART_RESET_ON = PART_USB;
  PART_RESET_OFF = PART_USB;
}
