/* SPDX-License-Identifier: GPL-3.0-only */
/* 2.4 GHz link to the controller: an LT8900-family radio chip on bit-banged SPI,
 * channel hopping, and three states, one step every 8 ms (radio_tick):
 *
 *   search     sends a beacon until a controller answers
 *   confirm    tells the controller it was heard
 *   connected  polls the controller for its buttons and sticks
 */
#include "chip.h"
#include "radio_packets.h"
#include "usb.h"

enum { RADIO_SEARCH = 1, RADIO_CONFIRM = 2, RADIO_CONNECTED = 4 };
static u8 g_radio_state;

static union radio_packet g_packet; /* the one being sent or received */
u8                        g_dongle_id[4];
static u8                 g_ctrl_id[4]; /* controller ID, latched on first contact */
static u8                 g_ctrl_id0;   /* first byte of the last ID received */
static u8                 g_tick_count;
static u8                 g_radio_miss_count; /* polls without an answer */
static u8                 g_link_fresh;       /* confirmed, no input packet yet */
static u8                 g_radio_channel;
static u8                 g_hop_lfsr[3]; /* 24-bit random number behind the hopping, high byte first */

/* ---------------------------------------------------------------- pins */

#define PIN_RESET (1u << 5) /* 0.5 */
#define PIN_MOSI (1u << 8)  /* 1.0 */
#define PIN_SCK (1u << 9)   /* 1.1 */
#define PIN_LED (1u << 17)  /* 2.1 */
#define PIN_CS (1u << 21)   /* 2.5 */
#define MISO() gpio_read_pin(0, 7)
#define PACKET_FLAG() gpio_read_pin(2, 7) /* a packet was sent, or one has arrived */

/* ---------------------------------------------------------------- radio chip */

/* LT8900 registers used here */
enum {
  REG_RF = 7,     /* bit 8 transmit, bit 7 receive, bits 6..0 channel */
  REG_SYNC0 = 36, /* sync word, low 16 bits */
  REG_SYNC3 = 39, /* sync word, high 16 bits */
  REG_PKT_CFG = 41,
  REG_STATUS = 48, /* bit 15 CRC error, bit 14 FEC23 error */
  REG_FIFO = 50,
  REG_FIFO_PTR = 52, /* 0x8080 = clear TX and RX FIFO pointers */
};
enum { PKT_CFG = 0xB0, PKT_CFG_AUTO_ACK = 0xB8 }; /* high byte: CRC, scrambling, length byte */

/* Register setup, in this order. `check`: it is read back to see if the chip is there. The values are
 * those of the official firmware. "Unknown": open drivers for this chip family have no name for it. */
static const struct {
  u8  reg, check;
  u16 value;
} k_radio_setup[] = {
    {0,           0, 0x6FE0      }, /* unknown */
    {1,           0, 0x5681      }, /* unknown */
    {2,           1, 0x6617      }, /* unknown */
    {4,           1, 0xB1A0      }, /* unknown */
    {5,           1, 0xC000      }, /* unknown */
    {REG_RF,      1, 0x0030      }, /* off, channel 48 */
    {8,           1, 0x6C90      }, /* unknown */
    {9,           1, 0x1840      }, /* transmitter: current 1, gain 0 */
    {10,          0, 0x7FFD      }, /* bit 0: crystal oscillator on */
    {11,          1, 0x0008      }, /* bit 8 clear: signal strength (RSSI) on */
    {12,          0, 0x0000      }, /* unknown */
    {13,          1, 0x48BD      }, /* unknown */
    {22,          1, 0x00FF      }, /* unknown */
    {23,          0, 0x8005      }, /* bit 2: calibrate the oscillator (VCO) before each packet */
    {24,          1, 0x0067      }, /* unknown */
    {25,          0, 0x1659      }, /* unknown */
    {26,          1, 0x19E0      }, /* unknown */
    {27,          1, 0x1300      }, /* bits 5..0: fine tuning of the crystal, none */
    {28,          0, 0x1800      }, /* unknown */
    {32,          1, 0x0820      }, /* packets: 1 byte preamble, 32-bit sync word, 4-bit trailer, FEC 2/3 */
    {33,          1, 0x63C7      }, /* delays for switching the oscillator and transmitter */
    {34,          1, 0x2000      }, /* delays before a packet is sent */
    {35,          1, 0x0380      }, /* bits 11..8: 3 attempts with automatic acknowledge */
    {REG_SYNC0,   1, 0x4231      }, /* sync word: replaced before the first packet */
    {37,          1, 0x8675      }, /* only for a sync word of 48 or 64 bits */
    {38,          1, 0x9A0B      }, /* the same */
    {REG_SYNC3,   1, 0xDCCF      }, /* sync word: replaced before the first packet */
    {40,          1, 0x4401      }, /* FIFO counts as empty at 8, full at 16; wrong bits in the sync word: 1 */
    {REG_PKT_CFG, 1, PKT_CFG << 8},
    {42,          1, 0xFDB0      }, /* bits 7..0: how long to wait for an acknowledge */
    {43,          1, 0x000F      }, /* scan of the signal strength: not used */
    {REG_FIFO,    0, 0x0000      },
};
enum { RADIO_SETUP_COUNT = sizeof k_radio_setup / sizeof k_radio_setup[0] };

/* ---------------------------------------------------------------- SPI
 * Mode: SCK idles low; the master changes MOSI while SCK is high and the chip
 * samples on the falling edge; MISO is read after the falling edge. */

/* With the call at least 1/8 us. */
static void spi_delay(void) {
  delay(1);
}

static void spi_write(u8 byte) {
  for (u8 bit = 0; bit < 8; bit++) {
    GPIO_SET = PIN_SCK;
    if (byte & 0x80) {
      GPIO_SET = PIN_MOSI;
    } else {
      GPIO_CLR = PIN_MOSI;
    }
    byte <<= 1;
    spi_delay();
    GPIO_CLR = PIN_SCK;
    spi_delay();
  }
  GPIO_CLR = PIN_SCK;
}

static u8 spi_read(void) {
  u8 byte = 0;
  for (u8 bit = 0; bit < 8; bit++) {
    GPIO_SET = PIN_SCK;
    byte <<= 1;
    spi_delay();
    GPIO_CLR = PIN_SCK;
    if (MISO()) {
      byte |= 1;
    }
  }
  GPIO_CLR = PIN_SCK;
  return byte;
}

static void reg_write(u8 reg, u8 hi, u8 lo) {
  GPIO_CLR = PIN_CS;
  spi_write(reg);
  spi_write(hi);
  spi_write(lo);
  GPIO_SET = PIN_CS;
}

static u16 reg_read(u8 reg) {
  GPIO_CLR = PIN_CS;
  spi_write(reg | 0x80);
  u8 hi = spi_read();
  u8 lo = spi_read();
  GPIO_SET = PIN_CS;
  return (u16)(hi << 8 | lo);
}

/* TX FIFO: length byte, then `count` bytes of g_packet. */
static void fifo_write(u8 count) {
  GPIO_CLR = PIN_CS;
  spi_write(REG_FIFO);
  spi_write(count);
  for (u8 i = 0; i < count; i++) {
    spi_write(g_packet.bytes[i]);
  }
  GPIO_CLR = PIN_SCK;
  GPIO_SET = PIN_CS;
}

/* RX FIFO: returns the length byte, copies `count` bytes to g_packet. */
static u8 fifo_read(u8 count) {
  GPIO_CLR = PIN_CS;
  spi_write(REG_FIFO | 0x80);
  u8 len = spi_read();
  for (u8 i = 0; i < count; i++) {
    g_packet.bytes[i] = spi_read();
  }
  GPIO_CLR = PIN_SCK;
  GPIO_SET = PIN_CS;
  return len;
}

static void fifo_clear(void) {
  reg_write(REG_FIFO_PTR, 0x80, 0x80);
}
static void radio_idle(void) {
  reg_write(REG_RF, 0, 0);
}

static void start_tx(u8 pkt_cfg_hi) {
  reg_write(REG_PKT_CFG, pkt_cfg_hi, 0);
  reg_write(REG_RF, 0x01, g_radio_channel);
  delay(10);
}

static void start_rx(u8 pkt_cfg_hi) {
  reg_write(REG_PKT_CFG, pkt_cfg_hi, 0);
  reg_write(REG_RF, 0x00, g_radio_channel | 0x80);
}

/* Sync words: a fixed one for pairing, one derived from the dongle ID after. */
static void set_pairing_syncword(void) {
  reg_write(REG_SYNC0, 0x33, 0x98);
  reg_write(REG_SYNC3, 0xBE, 0x66);
}

static void set_bound_syncword(void) {
  reg_write(REG_SYNC0, g_dongle_id[2], g_dongle_id[1]);
  reg_write(REG_SYNC3, g_dongle_id[3], 0x66);
}

/* ---------------------------------------------------------------- hopping */

/* 24-bit Galois LFSR (taps 0x800005) over g_hop_lfsr[0..2], high byte first. */
static void hop_lfsr_step(void) {
  u32 lfsr = (u32)g_hop_lfsr[0] << 16 | (u32)g_hop_lfsr[1] << 8 | g_hop_lfsr[2];
  u32 carry = lfsr & 1;
  if (carry) {
    lfsr ^= 0x800005;
  }
  lfsr = lfsr >> 1 | carry << 23;
  g_hop_lfsr[0] = (u8)(lfsr >> 16);
  g_hop_lfsr[1] = (u8)(lfsr >> 8);
  g_hop_lfsr[2] = (u8)lfsr;
}

/* Next channel: low 7 bits of the LFSR folded into 3..73. */
static void radio_next_channel(void) {
  hop_lfsr_step();
  u8 ch = g_hop_lfsr[2] & 0x7F;
  if (ch > 73) {
    ch -= 74;
  }
  if (ch < 3) {
    ch += 3;
  }
  g_radio_channel = ch;
}

/* ---------------------------------------------------------------- packets: see include/radio_packets.h */

enum { PAIRING_CHANNEL = 76 };

/* Waits, in delay()'s passes of 1/16 us. */
enum { SETTLE = 40, SETTLE_POLL = 400, RX_POLL = 40 };

static void packet_header(u8 type) {
  struct packet_header* header = &g_packet.header;
  header->dongle_id[0] = g_dongle_id[1];
  header->dongle_id[1] = g_dongle_id[2];
  header->dongle_id[2] = g_dongle_id[3];
  header->mark = PACKET_MARK;
  header->type = type;
}

static int header_ok(u8 type) {
  const struct packet_header* header = &g_packet.header;
  return header->mark == PACKET_MARK && header->dongle_id[2] == g_dongle_id[3] && header->dongle_id[1] == g_dongle_id[2] &&
         header->dongle_id[0] == g_dongle_id[1] && header->type == type;
}

/* Clears the FIFOs, sends `length` bytes of g_packet and then listens for an answer. */
static void send_then_listen(u8 length, u8 pkt_cfg_hi, u32 settle) {
  radio_idle();
  fifo_clear();
  fifo_write(length);
  start_tx(pkt_cfg_hi);
  while (!PACKET_FLAG()) {
  }
  delay(settle);
  radio_idle();
  fifo_clear();
  start_rx(pkt_cfg_hi);
  delay(12);
}

/* Waits for an answer of `length` bytes to be in g_packet. Returns 1 if it came in time,
 * without errors and with that length. */
static int answer_received(u8 length) {
  for (int polls = 0; polls < 301; polls++) {
    if (PACKET_FLAG()) {
      if (reg_read(REG_STATUS) & 0xC000) {
        return 0;
      }
      return fifo_read(length) == length;
    }
    delay(RX_POLL);
  }
  return 0;
}

/* ---------------------------------------------------------------- states */

/* Is it the controller this dongle first met since power-on? If there was none, it is now. */
static int is_my_controller(const u8* id) {
  if (!(g_ctrl_id[0] | g_ctrl_id[1] | g_ctrl_id[2] | g_ctrl_id[3])) {
    for (int i = 0; i < 4; i++) {
      g_ctrl_id[i] = id[i];
    }
  }
  for (int i = 0; i < 4; i++) {
    if (g_ctrl_id[i] != id[i]) {
      return 0;
    }
  }
  return 1;
}

/* A controller answers the beacon with its 4-byte ID, and with zeros before it if it
 * already knows this dongle: then there is nothing to confirm. */
static void tick_search(void) {
  set_pairing_syncword();
  g_radio_channel = PAIRING_CHANNEL;
  if (g_tick_count & 0x10) {
    GPIO_SET = PIN_LED; /* blink */
  } else {
    GPIO_CLR = PIN_LED;
  }

  packet_header(PACKET_BEACON);
  struct beacon* beacon = &g_packet.beacon;
  beacon->hop_lfsr[0] = g_hop_lfsr[0];
  beacon->hop_lfsr[1] = g_hop_lfsr[1];
  beacon->hop_lfsr[2] = g_hop_lfsr[2];
  beacon->id_sum = (u8)(g_dongle_id[1] + g_dongle_id[2] + g_dongle_id[3]);
  send_then_listen(sizeof *beacon, PKT_CFG, SETTLE);

  const struct beacon_answer* answer = &g_packet.beacon_answer;
  if (answer_received(sizeof *answer) && header_ok(PACKET_BEACON)) {
    g_ctrl_id0 = answer->controller_id[0];
    if (is_my_controller(answer->controller_id)) {
      int knows_me = !(answer->is_new[0] | answer->is_new[1] | answer->is_new[2]);
      g_radio_state = knows_me ? RADIO_CONNECTED : RADIO_CONFIRM;
      return;
    }
  }
  inputs_set_neutral();
  radio_idle();
}

static void tick_confirm(void) {
  g_radio_channel = PAIRING_CHANNEL;
  set_pairing_syncword();
  packet_header(PACKET_CONFIRM);
  struct confirm* confirm = &g_packet.confirm;
  confirm->pattern[0] = CONFIRM_PATTERN;
  confirm->pattern[1] = CONFIRM_PATTERN;
  confirm->pattern[2] = CONFIRM_PATTERN;
  confirm->controller_id0 = g_ctrl_id0;
  confirm->hop_lfsr_low = g_hop_lfsr[2];
  send_then_listen(sizeof *confirm, PKT_CFG, SETTLE);

  const struct confirm_answer* answer = &g_packet.confirm_answer;
  if (answer_received(sizeof *answer) && header_ok(PACKET_CONFIRM_ANSWER) &&
      (answer->pattern[0] | answer->pattern[1] | answer->pattern[2]) == CONFIRM_PATTERN) {
    set_bound_syncword();
    g_radio_state = RADIO_CONNECTED;
    g_link_fresh = 1;
    return;
  }
  g_radio_state = RADIO_SEARCH;
}

/* Right after the confirmation 4 misses in a row drop the link; once packets have
 * arrived it takes 101. */
static void tick_connected(void) {
  GPIO_CLR = PIN_LED; /* on */

  packet_header(PACKET_POLL);
  struct poll* poll = &g_packet.poll;
  poll->zero = 0;
  poll->rumble_big = g_rumble_big;
  poll->rumble_small = g_rumble_small;
  poll->controller_id0 = g_ctrl_id0;
  poll->hop_lfsr_low = g_hop_lfsr[2] & 0xFD;
  send_then_listen(sizeof *poll, PKT_CFG_AUTO_ACK, SETTLE_POLL);

  if (answer_received(sizeof g_packet.input) && header_ok(PACKET_POLL)) {
    input_packet_received(&g_packet.input);
    g_radio_miss_count = 0;
    g_link_fresh = 0;
    return;
  }
  g_radio_miss_count++;
  if (g_radio_miss_count <= (g_link_fresh ? 3 : 100)) {
    return;
  }
  g_radio_miss_count = 0;
  g_radio_channel = 0;
  g_radio_state = RADIO_SEARCH;
}

/* The timer interrupt, every 8 ms. */
void radio_tick(void) {
  g_tick_count++;
  radio_next_channel();
  switch (g_radio_state) {
    case RADIO_SEARCH:
      tick_search();
      break;
    case RADIO_CONFIRM:
      tick_confirm();
      break;
    case RADIO_CONNECTED:
      tick_connected();
      break;
  }
  mode_combo_check();
  usb_host_detect_tick();
}

/* ---------------------------------------------------------------- init */

static void radio_gpio_init(void) {
  gpio_init(2, 7, GPIO_INPUT, PULL_UP);    /* packet flag */
  gpio_init(0, 7, GPIO_INPUT, PULL_UP);    /* MISO */
  gpio_init(0, 5, GPIO_OUTPUT, PULL_NONE); /* RESET */
  gpio_init(2, 5, GPIO_OUTPUT, PULL_NONE); /* CS */
  gpio_init(1, 1, GPIO_OUTPUT, PULL_NONE); /* SCK */
  gpio_init(1, 0, GPIO_OUTPUT, PULL_NONE); /* MOSI */
  gpio_init(2, 1, GPIO_OUTPUT, PULL_NONE); /* LED */
  GPIO_CLR = PIN_SCK;
  GPIO_SET = PIN_MOSI;
  GPIO_CLR = PIN_RESET;
  GPIO_SET = PIN_CS;
  GPIO_CLR = PIN_LED;
}

static void radio_chip_setup(void) {
  for (int i = 0; i < RADIO_SETUP_COUNT; i++) {
    reg_write(k_radio_setup[i].reg, k_radio_setup[i].value >> 8, (u8)k_radio_setup[i].value);
  }
}

static int radio_chip_ok(void) {
  int ok = 1;
  for (int i = 0; i < RADIO_SETUP_COUNT; i++) {
    if (k_radio_setup[i].check && reg_read(k_radio_setup[i].reg) != k_radio_setup[i].value) {
      ok = 0;
    }
  }
  return ok;
}

/* Resets the chip and sets it up until it reads back right, at most 11 times. */
static void radio_chip_start(void) {
  for (int tries = 0; tries < 11; tries++) {
    GPIO_CLR = PIN_RESET;
    delay(DELAY_MS(25));
    GPIO_SET = PIN_RESET;
    delay(DELAY_MS(25));
    radio_chip_setup();
    delay(DELAY_MS(5));
    if (radio_chip_ok()) {
      return;
    }
  }
}

void radio_init(void) {
  u32 id = CHIP_UID[0] ^ CHIP_UID[1] ^ CHIP_UID[2] ^ CHIP_UID[3];
  g_dongle_id[0] = (u8)(id >> 24);
  g_dongle_id[1] = (u8)(id >> 16);
  g_dongle_id[2] = (u8)(id >> 8);
  g_dongle_id[3] = (u8)id;

  radio_gpio_init();
  radio_chip_start();
  radio_idle();

  g_radio_state = RADIO_SEARCH;
  set_pairing_syncword();
  g_radio_miss_count = 0;
  g_radio_channel = 0;
  g_hop_lfsr[0] = g_dongle_id[1];
  g_hop_lfsr[1] = g_dongle_id[2];
  g_hop_lfsr[2] = g_dongle_id[3];
  fifo_clear();
  radio_idle();
}
