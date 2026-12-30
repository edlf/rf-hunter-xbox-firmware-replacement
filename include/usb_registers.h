/* SPDX-License-Identifier: GPL-3.0-only */
/* The registers of the USB block, for the firmware and the bootloader. It is like Mentor's
 * MUSB, with registers of one byte. src/usb_drv.c describes how it behaves.
 */
#ifndef USB_REGISTERS_H
#define USB_REGISTERS_H

#include "chip.h"

#define USB(offset) REG8(0x40060000u + (offset))
enum {
  FADDR = 0x00, /* the dongle's address */
  POWER = 0x01,
  INTRIN = 0x02,  /* what happened, one bit per endpoint: IN and endpoint 0 */
  INTROUT = 0x04, /* the same for OUT */
  INTRUSB = 0x06, /* INT_* */
  INTRINE = 0x07, /* which of them cause an interrupt */
  INTROUTE = 0x09,
  INTRUSBE = 0x0B,
  INDEX = 0x0E,  /* the endpoint that 0x10 to 0x1F are about */
  TXMAXP = 0x10, /* packet size / 8 */
  CSR0 = 0x11,   /* endpoint 0: CSR0_* */
  TXCSRL = 0x11, /* the others: TX_* */
  TXCSRH = 0x12, /* TXH_* */
  RXMAXP = 0x13,
  RXCSRL = 0x14, /* RX_* */
  RXCSRH = 0x15, /* RXH_* */
  COUNT0 = 0x16, /* length of the packet that arrived, low byte */
  COUNT1 = 0x17,
  TXFIFO = 0x1C, /* where its FIFO is, and how big */
  RXFIFO = 0x1E,
  FIFO0 = 0x20, /* the data; of endpoint n at 0x20 + 4n */
  FIFO1 = 0x24,
};
enum {
  CSR0_RX_READY = 0x01,
  CSR0_TX_READY = 0x02,
  CSR0_SENT_STALL = 0x04,
  CSR0_DATA_END = 0x08,
  CSR0_SETUP_END = 0x10,
  CSR0_SEND_STALL = 0x20,
  CSR0_RX_DONE = 0x40,
  CSR0_SETUP_END_DONE = 0x80
};
enum { TX_READY = 0x01, TX_NOT_EMPTY = 0x02, TX_UNDERRUN = 0x04, TX_FLUSH = 0x08, TX_SEND_STALL = 0x10, TX_SENT_STALL = 0x20, TX_CLEAR_TOGGLE = 0x40 };
enum { TXH_FORCE_TOGGLE = 0x08, TXH_MODE_IN = 0x20, TXH_ISO = 0x40 };
enum { RX_READY = 0x01, RX_FULL = 0x02, RX_OVERRUN = 0x04, RX_FLUSH = 0x10, RX_SEND_STALL = 0x20, RX_SENT_STALL = 0x40, RX_CLEAR_TOGGLE = 0x80 };
enum { RXH_ISO = 0x40 };
enum { FIFO_DOUBLE = 0x10, FIFO_64_BYTES = 0x60 }; /* the second byte of TXFIFO and RXFIFO */
enum { INT_SUSPEND = 0x01, INT_RESUME = 0x02, INT_RESET = 0x04, INT_USED = 0x2F };

/* The connection to the bus. While the pull-up is off, the dongle looks unplugged. */
#define USB_CTRL REG32(0x40000208u)
enum { USB_CTRL_AT_START = 0x3E /* unknown; cleared at the start */, USB_PULLUP_OFF = 0x80 };

/* The PHY, the part that drives the two wires. Little is known about it. */
#define PHY_CTRL REG32(0x4000F000)
#define PHY_CONFIG REG32(0x4000F004)
#define PHY_FLAGS REG32(0x4000F008)
#define PHY_CLEAR REG32(0x4000F00C) /* clears PHY_FLAGS */
enum { PHY_FLAG = 0x04 };

#endif
