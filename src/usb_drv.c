/* SPDX-License-Identifier: GPL-3.0-only */
/* Register-level USB driver: endpoints, FIFOs and the USB interrupt.
 *
 * The USB block is MUSB-like: byte registers, an INDEX register that selects which
 * endpoint the CSR registers at 0x10..0x1F show, and reads that clear status (the
 * interrupt registers, the FIFOs). So the order and number of register accesses
 * matters: it is the official firmware's, tested against it. Change with care.
 *
 * Not obvious:
 *  - The IN endpoint code reads TXCSR before it selects the endpoint, so it sees the
 *    CSR of whatever endpoint INDEX still points at.
 *  - Of the byte count of a received packet only the low byte is used.
 */
#include "chip.h"
#include "usb.h"
#include "usb_registers.h"

struct usb_dev g_usb_dev;
u8             g_usb_serial_desc[26] = {sizeof g_usb_serial_desc, DESC_STRING}; /* the digits are filled in */
_Alignas(4) u8 g_control_data[64];
_Alignas(4) u8 g_output_report[64];
_Alignas(4) u8 g_input_report[64];

static void set_bits(u32 reg, u32 bits) {
  USB(reg) |= bits;
}
static void clear_bits(u32 reg, u32 bits) {
  USB(reg) &= ~bits;
}

/* ---------------------------------------------------------------- FIFOs */

static void fifo_read(u32 ep, u8* buf, u32 len) {
  volatile u8* fifo = &USB(FIFO0) + ep * 4;
  for (u32 i = 0; i < len; i++) {
    buf[i] = *fifo;
  }
}

static void fifo_write(u32 ep, const u8* buf, u32 len) {
  volatile u8* fifo = &USB(FIFO0) + ep * 4;
  for (u32 i = 0; i < len; i++) {
    *fifo = buf[i];
  }
}

/* Gives the endpoint INDEX selects a FIFO of 64 bytes at this address, or two of them. `reg` is TXFIFO or RXFIFO. */
static void fifo_config(u32 reg, u32 addr, u32 double_buffered) {
  addr >>= 3;
  USB(reg) = (u8)addr;
  USB(reg + 1) = ((addr >> 8) & 0xF) | (double_buffered ? FIFO_DOUBLE : 0) | FIFO_64_BYTES;
}

/* ---------------------------------------------------------------- endpoints
 * `ep` is an endpoint number as in the descriptors: 0x80 and up are IN. */

static struct usb_ep* find_endpoint(struct usb_dev* dev, u32 ep) {
  return (ep & 0x80) ? &dev->in[ep & 0x7F] : &dev->out[ep & 0x7F];
}

void usb_ep_set_fifo(struct usb_dev* dev, u32 ep, u32 double_buffered, u32 fifo) {
  struct usb_ep* endpoint = find_endpoint(dev, ep);
  endpoint->double_buffered = double_buffered;
  endpoint->fifo = fifo;
}

/* Works on the endpoint INDEX already selects. */
void usb_ep_close(u32 ep) {
  fifo_config(ep & 0x80 ? TXFIFO : RXFIFO, 0, 0);
}

static void open_in(const struct usb_ep* endpoint) {
  USB(TXMAXP) = ((u8)endpoint->maxpacket + 7) >> 3;
  set_bits(INTRINE, 1u << endpoint->num);
  set_bits(TXCSRH, TXH_MODE_IN);
  clear_bits(TXCSRH, TXH_ISO);
  set_bits(TXCSRH, TXH_FORCE_TOGGLE);
  if (USB(TXCSRL) & TX_NOT_EMPTY) {
    set_bits(TXCSRL, TX_FLUSH);
    if (endpoint->double_buffered) {
      set_bits(TXCSRL, TX_FLUSH);
    }
  }
  set_bits(TXCSRL, TX_CLEAR_TOGGLE);
}

static void open_out(const struct usb_ep* endpoint) {
  USB(RXMAXP) = ((u8)endpoint->maxpacket + 7) >> 3;
  set_bits(INTROUTE, 1u << endpoint->num);
  set_bits(RXCSRL, RX_CLEAR_TOGGLE);
  clear_bits(RXCSRH, RXH_ISO);
  if (USB(RXCSRL) & RX_FULL) {
    set_bits(RXCSRL, RX_FLUSH);
    if (endpoint->double_buffered) {
      set_bits(RXCSRL, RX_FLUSH);
    }
  }
}

/* Endpoint 0 is for control requests, the others are interrupt endpoints. */
void usb_ep_open(struct usb_dev* dev, u32 ep, u32 max_packet) {
  struct usb_ep* endpoint = find_endpoint(dev, ep);
  u32            in = ep & 0x80;
  endpoint->num = ep & 0x7F;
  endpoint->maxpacket = max_packet;
  if (endpoint->num == 0) {
    endpoint->ctl_len = 0;
    endpoint->total_len = 0;
  }
  endpoint->to_send = 0;
  endpoint->rem_len = 0;
  endpoint->xfer_count = 0;
  endpoint->is_stall = 0;
  USB(INDEX) = endpoint->num;
  fifo_config(in ? TXFIFO : RXFIFO, (u16)endpoint->fifo, endpoint->double_buffered);
  if (endpoint->num == 0) {
    set_bits(INTRINE, 1);
  } else if (in) {
    open_in(endpoint);
  } else {
    open_out(endpoint);
  }
}

void usb_ep_stall(struct usb_dev* dev, u32 ep) {
  struct usb_ep* endpoint = find_endpoint(dev, ep);
  USB(INDEX) = ep & 0x7F;
  endpoint->is_stall = 1;
  if (endpoint->num == 0) {
    set_bits(CSR0, CSR0_SEND_STALL);
  } else if (ep & 0x80) {
    set_bits(TXCSRL, TX_SEND_STALL);
  } else {
    set_bits(RXCSRL, RX_SEND_STALL);
  }
}

/* Works on the endpoint INDEX already selects. */
void usb_ep_clear_stall(struct usb_dev* dev, u32 ep) {
  if ((ep & 0x7F) == 0) {
    return;
  }
  if (ep & 0x80) {
    clear_bits(TXCSRH, TXH_FORCE_TOGGLE);
    clear_bits(TXCSRL, TX_SEND_STALL);
  } else {
    set_bits(RXCSRL, RX_CLEAR_TOGGLE);
    clear_bits(RXCSRL, RX_SENT_STALL);
  }
  find_endpoint(dev, ep)->is_stall = 0;
}

/* Where the next `len` bytes from the host go. */
void usb_ep_prepare_rx(struct usb_dev* dev, u32 ep, u8* buf, u32 len) {
  struct usb_ep* endpoint = &dev->out[ep & 0x7F];
  endpoint->to_fill = buf;
  endpoint->xfer_count = 0;
  endpoint->rem_len = len > endpoint->maxpacket ? len - endpoint->maxpacket : 0;
}

/* Sends the first packet of buf; the rest goes out as the host collects them. */
void usb_ep_transmit(struct usb_dev* dev, u32 ep, const u8* buf, u32 len) {
  struct usb_ep* endpoint = &dev->in[ep & 0x7F];
  u32            chunk = len < endpoint->maxpacket ? len : endpoint->maxpacket;
  USB(INDEX) = endpoint->num;
  endpoint->rem_len = len - chunk;
  fifo_write(endpoint->num, buf, chunk);
  if (endpoint->num) {
    set_bits(TXCSRL, TX_READY);
  } else {
    set_bits(CSR0, CSR0_TX_READY);
  }
  if (endpoint->num == 0 && chunk < endpoint->maxpacket) { /* a short packet ends the data stage */
    usb_ep0_send_status();
    endpoint->ctl_len = 0;
    endpoint->total_len = 0;
    dev->ep0_state = EP0_IDLE;
  }
  endpoint->to_send = buf + chunk;
}

void usb_ep0_send_status(void) {
  if (!(USB(CSR0) & CSR0_DATA_END)) {
    set_bits(CSR0, CSR0_DATA_END);
  }
}

/* Does an IN endpoint still have something to send? */
u32 usb_ep_busy(const struct usb_ep* endpoint) {
  USB(INDEX) = endpoint->num;
  if (endpoint->num == 0) {
    return (USB(CSR0) & CSR0_TX_READY) != 0;
  }
  u32 not_empty = USB(TXCSRL) & TX_NOT_EMPTY;
  u32 ready = USB(TXCSRL) & TX_READY;
  return (not_empty | ready) != 0;
}

void usb_drop_unsent_report(void) {
  const struct usb_ep* endpoint = &g_usb_dev.in[EP_IN & 0x7F];
  if (!usb_ep_busy(endpoint)) {
    return;
  }
  set_bits(TXCSRL, TX_FLUSH);
  if (endpoint->double_buffered) {
    set_bits(TXCSRL, TX_FLUSH);
  }
}

/* ---------------------------------------------------------------- the interrupt */

static void set_address(struct usb_dev* dev, u32 addr) {
  dev->address = addr;
  USB(FADDR) = addr & 0x7F;
}

/* A new request. */
static void ep0_setup(struct usb_dev* dev, u32 csr) {
  if (!(csr & CSR0_RX_READY)) {
    return;
  }
  u32 count = USB(COUNT0);
  dev->out[0].xfer_count = count;
  fifo_read(0, dev->setup, count < sizeof dev->setup ? count : sizeof dev->setup);
  set_bits(CSR0, CSR0_RX_DONE);
  usbd_setup_stage(dev);
}

/* Data of a request from the host. */
static void ep0_data_out(struct usb_dev* dev) {
  struct usb_ep* endpoint = &dev->out[0];
  if (!(USB(CSR0) & CSR0_RX_READY)) {
    return;
  }
  u32 count = USB(COUNT0);
  endpoint->xfer_count = count;
  if (count) {
    fifo_read(0, endpoint->to_fill, count);
    endpoint->to_fill += count;
  }
  set_bits(CSR0, CSR0_RX_DONE);
  usbd_data_out_stage(dev, 0);
}

static void ep0_irq(struct usb_dev* dev) {
  USB(INDEX) = 0;
  u32 csr = USB(CSR0);
  if (csr & CSR0_SENT_STALL) {
    clear_bits(CSR0, CSR0_SENT_STALL);
    dev->out[0].is_stall = 0;
    dev->ep0_state = EP0_IDLE;
  }
  if (csr & CSR0_SETUP_END) {
    set_bits(CSR0, CSR0_SETUP_END_DONE);
    if (dev->state == DEV_ADDRESSED && g_usb_new_address) {
      set_address(dev, g_usb_new_address);
      g_usb_new_address = 0;
    }
    dev->ep0_state = EP0_IDLE;
  }
  if (dev->ep0_state == EP0_IDLE) {
    ep0_setup(dev, csr);
  }
  if (dev->ep0_state == EP0_DATA_IN) {
    usbd_data_in_stage(dev);
  }
  if (dev->ep0_state == EP0_DATA_OUT) {
    ep0_data_out(dev);
  }
}

/* An output report arrived. */
static void out_irq(struct usb_dev* dev, u32 ep) {
  USB(INDEX) = ep;
  struct usb_ep* endpoint = &dev->out[ep];
  u32            csr = USB(RXCSRL);
  if (csr & RX_SENT_STALL) {
    clear_bits(RXCSRL, RX_SENT_STALL);
    set_bits(RXCSRL, RX_CLEAR_TOGGLE);
    endpoint->is_stall = 0;
  }
  if (csr & RX_OVERRUN) {
    clear_bits(RXCSRL, RX_OVERRUN);
  }
  if (!(csr & RX_READY)) {
    return;
  }
  (void)USB(COUNT1);
  u32 len = USB(COUNT0);
  if (len) {
    fifo_read(ep, endpoint->to_fill, len);
    endpoint->xfer_count += len;
    endpoint->to_fill += len;
  }
  clear_bits(RXCSRL, RX_READY);
  if (endpoint->rem_len && endpoint->xfer_count >= endpoint->maxpacket) {
    usb_ep_prepare_rx(dev, endpoint->num, endpoint->to_fill, (u16)endpoint->rem_len);
  } else {
    usbd_data_out_stage(dev, ep);
  }
}

/* The host has collected an input report: here is the next one. */
static void in_irq(struct usb_dev* dev, u32 ep) {
  u32 csr = USB(TXCSRL);
  (void)USB(TXCSRH);
  USB(INDEX) = ep;
  struct usb_ep* endpoint = &dev->in[ep];
  if (csr & TX_SENT_STALL) {
    clear_bits(TXCSRL, TX_SENT_STALL);
    set_bits(TXCSRL, TX_CLEAR_TOGGLE);
    endpoint->is_stall = 0;
  }
  if (csr & TX_UNDERRUN) {
    clear_bits(TXCSRL, TX_UNDERRUN);
  }
  if (endpoint->rem_len) {
    usb_ep_transmit(dev, endpoint->num, endpoint->to_send, endpoint->rem_len);
  } else {
    dev->class->send_report(g_input_report);
  }
}

static u32 lowest_endpoint(u32 bits) /* 1..7: endpoint 0 has its own bit check */
{
  u32 ep = 1;
  while (!(bits >> ep & 1)) {
    ep++;
  }
  return ep;
}

void IRQ13_Handler(void) {
  struct usb_dev* dev = &g_usb_dev;
  u32             in = USB(INTRIN);
  u32             out = USB(INTROUT);
  u32             bus = USB(INTRUSB);
  if (bus & INT_RESUME) {
    set_bits(POWER, 1);
    usbd_resume(dev);
  }
  if (bus & INT_RESET) {
    usbd_reset(dev);
    set_address(dev, 0);
    USB(INTRUSBE) = INT_USED;
    set_bits(POWER, 1);
  }
  while (in | out) {
    if (in & 1) {
      ep0_irq(dev);
    }
    if (out >> 1) {
      out_irq(dev, lowest_endpoint(out));
    }
    if (in >> 1) {
      in_irq(dev, lowest_endpoint(in));
    }
    in = USB(INTRIN);
    out = USB(INTROUT);
  }
  if (bus & INT_SUSPEND) {
    usbd_suspend(dev);
  }
}

/* ---------------------------------------------------------------- start and stop */

void usb_clock_init(void) {
  USB_CTRL &= ~USB_PULLUP_OFF;
  clock_enable(PART_USB, 1);
  clock_reset(PART_USB, 1);
  delay(DELAY_MS(32));
  clock_reset(PART_USB, 0);
}

void usb_phy_init(void) {
  clock_enable(PART_USB_PHY, 1);
  PHY_CONFIG = 12000 | (0x1Eu << 16) | 0x20000000u;
  PHY_CTRL = 0x40 | ((UNKNOWN_28 & 0xFF) << 8);
  PHY_CTRL |= 0x04;
  PHY_CLEAR |= PHY_FLAG;
  irq_enable(IRQ_USB_CLOCK, 3);
  PHY_CTRL |= 0x20;
}

void IRQ11_Handler(void) {
  if (PHY_FLAGS & PHY_FLAG) {
    PHY_CLEAR |= PHY_FLAG;
  }
}

/* Clears the pending interrupts: reading the registers does it. */
static void clear_interrupts(void) {
  (void)USB(INTRUSB);
  (void)USB(INTROUT);
  (void)USB(INTRIN);
}

void usb_core_reset_state(struct usb_dev* dev) {
  dev->ep0_state = EP0_IDLE;
  dev->state = DEV_DEFAULT;
  dev->address = 0;
  dev->remote_wakeup = 0;
  USB(POWER) = 0;
  clear_interrupts();
  USB(INTRUSBE) = INT_USED;
}

/* To the host it looks as if the dongle was unplugged. */
void usb_disconnect(void) {
  USB_CTRL |= USB_PULLUP_OFF;
  USB(POWER) = 0;
  USB(INTRUSBE) = 0;
  clear_interrupts();
  USB(FADDR) = 0;
  g_usb_dev.state = DEV_DEFAULT;
}

void usb_soft_disconnect(void) {
  usb_disconnect();
  NVIC_DISABLE = 1u << IRQ_USB;
  __asm volatile("dsb" ::: "memory");
  __asm volatile("isb" ::: "memory");
}

/* `digits` hex digits of value, most significant first, as UTF-16. */
static void hex_to_utf16(u32 value, u8* out, u32 digits) {
  for (u32 i = 0; i < digits; i++) {
    out[2 * i] = "0123456789ABCDEF"[value >> 28];
    out[2 * i + 1] = 0;
    value <<= 4;
  }
}

void usb_make_serial_string(void) {
  u32 w0 = CHIP_UID[0], w1 = CHIP_UID[1], w2 = CHIP_UID[2];
  if (w0 + w2 == 0) {
    return;
  }
  hex_to_utf16(w0 + w2, &g_usb_serial_desc[2], 8);
  hex_to_utf16(w1, &g_usb_serial_desc[2 + 2 * 8], 4);
}
